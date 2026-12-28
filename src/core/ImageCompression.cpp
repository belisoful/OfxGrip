// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ImageCompression.hpp>

#include <ofxgrip/core/Codec.hpp>

#include "SystemImageCodecs.hpp"

#include <algorithm>
#include <climits>
#include <cstring>
#include <map>
#include <mutex>
#include <shared_mutex>

#if defined(__APPLE__)
#include <compression.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

std::string_view toString(Compression compression) noexcept
{
	switch (compression) {
	case Compression::None: return "none";
	case Compression::LZFSE: return "lzfse";
	case Compression::LZ4: return "lz4";
	case Compression::Zlib: return "zlib";
	case Compression::LZMA: return "lzma";
	case Compression::JPEG: return "jpeg";
	case Compression::HEIC: return "heic";
	case Compression::AVIF: return "avif";
	}
	return "unknown";
}

bool isLossy(Compression compression) noexcept
{
	return compression == Compression::JPEG || compression == Compression::HEIC || compression == Compression::AVIF;
}

namespace {

// The LZ4 block format: the last 5 bytes are always literals, and the last match starts at
// least 12 bytes before the end.
constexpr std::size_t kLastLiterals = 5;
constexpr std::size_t kMatchFindLimit = 12;
constexpr std::size_t kMinMatch = 4;
constexpr std::size_t kMaxOffset = 65535;
constexpr unsigned kHashBits = 16;

std::uint32_t read32(const std::uint8_t* p) noexcept
{
	std::uint32_t v = 0;
	std::memcpy(&v, p, 4);
	return v;
}

std::uint32_t hashOf(std::uint32_t sequence) noexcept
{
	return (sequence * 2654435761u) >> (32 - kHashBits);
}

void appendLength(Bytes& out, std::size_t remainder)
{
	while (remainder >= 255) {
		out.push_back(255);
		remainder -= 255;
	}
	out.push_back(static_cast<std::uint8_t>(remainder));
}

void appendSequence(Bytes& out, const std::uint8_t* literals, std::size_t literalLength, std::size_t offset, std::size_t matchLength)
{
	const std::size_t matchCode = matchLength - kMinMatch;
	out.push_back(static_cast<std::uint8_t>((std::min<std::size_t>(literalLength, 15) << 4) | std::min<std::size_t>(matchCode, 15)));
	if (literalLength >= 15) {
		appendLength(out, literalLength - 15);
	}
	out.insert(out.end(), literals, literals + literalLength);
	out.push_back(static_cast<std::uint8_t>(offset & 0xFF));
	out.push_back(static_cast<std::uint8_t>(offset >> 8));
	if (matchCode >= 15) {
		appendLength(out, matchCode - 15);
	}
}

void appendLastLiterals(Bytes& out, const std::uint8_t* literals, std::size_t literalLength)
{
	out.push_back(static_cast<std::uint8_t>(std::min<std::size_t>(literalLength, 15) << 4));
	if (literalLength >= 15) {
		appendLength(out, literalLength - 15);
	}
	out.insert(out.end(), literals, literals + literalLength);
}

/*! Reads an LZ4 length extension. False when the input ends or the length passes `limit`. */
bool readLength(std::span<const std::uint8_t> in, std::size_t& ip, std::size_t& length, std::size_t limit)
{
	std::uint8_t b = 255;
	while (b == 255) {
		if (ip >= in.size()) {
			return false;
		}
		b = in[ip++];
		length += b;
		if (length > limit) {
			return false;
		}
	}
	return true;
}

// The built-in codec's filter: a horizontal delta per channel on each component's bits,
// then the components' bytes grouped by significance. Both are exact inverses, and they turn
// smooth image data into long runs LZ4 finds.
constexpr std::uint8_t kFilterDeltaShuffle = 1;

template <typename T>
void deltaRows(std::uint8_t* data, const ImageGeometry& g, bool forward)
{
	const std::size_t channels = componentCount(g.components);
	const std::size_t rowUnits = static_cast<std::size_t>(g.width) * channels;
	for (int y = 0; y < g.height; ++y) {
		std::uint8_t* row = data + static_cast<std::size_t>(y) * g.rowBytes();
		if (forward) {
			for (std::size_t i = rowUnits; i-- > channels;) {
				T a = 0;
				T b = 0;
				std::memcpy(&a, row + i * sizeof(T), sizeof(T));
				std::memcpy(&b, row + (i - channels) * sizeof(T), sizeof(T));
				const T d = static_cast<T>(a - b);
				std::memcpy(row + i * sizeof(T), &d, sizeof(T));
			}
		} else {
			for (std::size_t i = channels; i < rowUnits; ++i) {
				T a = 0;
				T b = 0;
				std::memcpy(&a, row + i * sizeof(T), sizeof(T));
				std::memcpy(&b, row + (i - channels) * sizeof(T), sizeof(T));
				const T s = static_cast<T>(a + b);
				std::memcpy(row + i * sizeof(T), &s, sizeof(T));
			}
		}
	}
}

void delta(Bytes& data, const ImageGeometry& g, bool forward)
{
	switch (bytesPerComponent(g.depth)) {
	case 1: deltaRows<std::uint8_t>(data.data(), g, forward); break;
	case 2: deltaRows<std::uint16_t>(data.data(), g, forward); break;
	case 4: deltaRows<std::uint32_t>(data.data(), g, forward); break;
	default: break;
	}
}

Bytes shuffle(const Bytes& data, std::size_t unit, bool forward)
{
	if (unit <= 1) {
		return data;
	}
	const std::size_t units = data.size() / unit;
	Bytes out(data.size());
	for (std::size_t i = 0; i < units; ++i) {
		for (std::size_t b = 0; b < unit; ++b) {
			if (forward) {
				out[b * units + i] = data[i * unit + b];
			} else {
				out[i * unit + b] = data[b * units + i];
			}
		}
	}
	return out;
}

using ByteCompress = std::optional<Bytes> (*)(std::span<const std::uint8_t> data);
using ByteDecompress = std::optional<Bytes> (*)(std::span<const std::uint8_t> block, std::size_t length);

/*! A lossless codec over a byte compressor: the filter byte, then the filtered pixels
    compressed. LZ4 and the system's lossless codecs share it. */
class FilteredImageCodec final : public ImageCodec {
public:
	FilteredImageCodec(Compression compression, ByteCompress compress, ByteDecompress decompress) noexcept : compression_(compression), compress_(compress), decompress_(decompress) {}
	Compression compression() const noexcept override { return compression_; }
	std::optional<Bytes> encode(const ImageGeometry& geometry, std::span<const std::uint8_t> pixels, float) const override
	{
		if (!geometry.valid() || pixels.size() != geometry.byteCount()) {
			return std::nullopt;
		}
		Bytes filtered(pixels.begin(), pixels.end());
		delta(filtered, geometry, true);
		filtered = shuffle(filtered, bytesPerComponent(geometry.depth), true);
		std::optional<Bytes> block = compress_(filtered);
		if (!block || block->size() + 1 >= pixels.size()) {
			return std::nullopt;
		}
		Bytes payload;
		payload.reserve(block->size() + 1);
		payload.push_back(kFilterDeltaShuffle);
		payload.insert(payload.end(), block->begin(), block->end());
		return payload;
	}
	std::optional<Bytes> decode(const ImageGeometry& geometry, std::span<const std::uint8_t> payload) const override
	{
		if (!geometry.valid() || payload.empty() || payload[0] != kFilterDeltaShuffle) {
			return std::nullopt;
		}
		std::optional<Bytes> filtered = decompress_(payload.subspan(1), geometry.byteCount());
		if (!filtered) {
			return std::nullopt;
		}
		Bytes pixels = shuffle(*filtered, bytesPerComponent(geometry.depth), false);
		delta(pixels, geometry, false);
		return pixels;
	}

private:
	Compression compression_;
	ByteCompress compress_;
	ByteDecompress decompress_;
};

#if defined(__APPLE__)

// The Compression library's formats: raw DEFLATE for zlib, and the xz container for LZMA. They
// are the formats FxGrip's payloads use.
template <compression_algorithm Algorithm>
std::optional<Bytes> systemCompress(std::span<const std::uint8_t> data)
{
	if (data.empty()) {
		return std::nullopt;
	}
	Bytes out(data.size());
	const std::size_t written = compression_encode_buffer(out.data(), out.size(), data.data(), data.size(), nullptr, Algorithm);
	if (written == 0 || written >= data.size()) {
		return std::nullopt;
	}
	out.resize(written);
	return out;
}

template <compression_algorithm Algorithm>
std::optional<Bytes> systemDecompress(std::span<const std::uint8_t> block, std::size_t length)
{
	if (block.empty() || length == 0) {
		return std::nullopt;
	}
	// `length` is a claim of the data, so the buffer grows to it only as the block fills it. One spare
	// byte: a block that holds more than `length` fills it, and the count shows it.
	constexpr std::size_t kFirstCapacity = std::size_t{1} << 20;
	Bytes out(std::min(length + 1, std::max(kFirstCapacity, block.size() * 4)));
	std::size_t written = 0;
	compression_stream stream{};
	if (compression_stream_init(&stream, COMPRESSION_STREAM_DECODE, Algorithm) != COMPRESSION_STATUS_OK) {
		return std::nullopt;
	}
	stream.src_ptr = block.data();
	stream.src_size = block.size();
	compression_status status = COMPRESSION_STATUS_OK;
	while (status == COMPRESSION_STATUS_OK && written < length + 1) {
		if (written == out.size()) {
			out.resize(std::min(length + 1, out.size() * 4));
		}
		stream.dst_ptr = out.data() + written;
		stream.dst_size = out.size() - written;
		const std::size_t room = stream.dst_size;
		const std::size_t left = stream.src_size;
		status = compression_stream_process(&stream, COMPRESSION_STREAM_FINALIZE);
		written += room - stream.dst_size;
		if (stream.dst_size == room && stream.src_size == left) {
			break;
		}
	}
	compression_stream_destroy(&stream);
	if (status == COMPRESSION_STATUS_ERROR || written != length) {
		return std::nullopt;
	}
	out.resize(length);
	return out;
}

#endif

/*! LZ4, and the codecs the operating system provides. */
std::map<Compression, std::shared_ptr<const ImageCodec>> builtInCodecs()
{
	std::map<Compression, std::shared_ptr<const ImageCodec>> codecs;
	codecs[Compression::LZ4] = std::make_shared<FilteredImageCodec>(Compression::LZ4, &lz4Compress, &lz4Decompress);
#if defined(__APPLE__)
	codecs[Compression::LZFSE] = std::make_shared<FilteredImageCodec>(Compression::LZFSE, &systemCompress<COMPRESSION_LZFSE>, &systemDecompress<COMPRESSION_LZFSE>);
	codecs[Compression::Zlib] = std::make_shared<FilteredImageCodec>(Compression::Zlib, &systemCompress<COMPRESSION_ZLIB>, &systemDecompress<COMPRESSION_ZLIB>);
	codecs[Compression::LZMA] = std::make_shared<FilteredImageCodec>(Compression::LZMA, &systemCompress<COMPRESSION_LZMA>, &systemDecompress<COMPRESSION_LZMA>);
	addImageIOCodecs(codecs);
#elif defined(__linux__)
	if (linuxZlibAvailable()) {
		codecs[Compression::Zlib] = std::make_shared<FilteredImageCodec>(Compression::Zlib, &linuxDeflate, &linuxInflate);
	}
	if (linuxLzmaAvailable()) {
		codecs[Compression::LZMA] = std::make_shared<FilteredImageCodec>(Compression::LZMA, &linuxXzCompress, &linuxXzDecompress);
	}
#elif defined(_WIN32)
	addWicCodecs(codecs);
#endif
	return codecs;
}

struct CodecTable {
	std::shared_mutex mutex;
	std::map<Compression, std::shared_ptr<const ImageCodec>> codecs{builtInCodecs()};
};

// Never destroyed, so a plug-in's codec stays valid while the binary unloads.
CodecTable& codecTable()
{
	static CodecTable* table = new CodecTable;
	return *table;
}

constexpr char kEnvelopeSignature[4] = {'O', 'G', 'z', '1'};
constexpr std::uint8_t kEnvelopeVersion = 1;
constexpr std::size_t kEnvelopeHeaderLength = 4 + 1 + 1 + 8;

/*! A byte payload as a codec sees it: one row of single-channel bytes. */
ImageGeometry byteGeometry(std::size_t length) noexcept
{
	return ImageGeometry{static_cast<int>(length), 1, BitDepth::UInt8, Components::Alpha};
}

}  // namespace

void ImageCodecs::add(std::shared_ptr<const ImageCodec> codec)
{
	if (!codec || codec->compression() == Compression::None) {
		return;
	}
	CodecTable& table = codecTable();
	std::unique_lock lock(table.mutex);
	table.codecs[codec->compression()] = std::move(codec);
}

void ImageCodecs::remove(Compression compression)
{
	CodecTable& table = codecTable();
	std::unique_lock lock(table.mutex);
	std::map<Compression, std::shared_ptr<const ImageCodec>> builtIn = builtInCodecs();
	if (auto it = builtIn.find(compression); it != builtIn.end()) {
		table.codecs[compression] = it->second;
		return;
	}
	table.codecs.erase(compression);
}

std::shared_ptr<const ImageCodec> ImageCodecs::find(Compression compression)
{
	CodecTable& table = codecTable();
	std::shared_lock lock(table.mutex);
	auto it = table.codecs.find(compression);
	return it != table.codecs.end() ? it->second : nullptr;
}

std::optional<Bytes> lz4Compress(std::span<const std::uint8_t> data)
{
	const std::size_t n = data.size();
	if (n == 0) {
		return std::nullopt;
	}
	Bytes out;
	out.reserve(n + n / 255 + 16);
	const std::uint8_t* base = data.data();
	std::size_t anchor = 0;
	if (n > kMatchFindLimit) {
		std::vector<std::int64_t> table(std::size_t{1} << kHashBits, -1);
		const std::size_t matchEnd = n - kLastLiterals;
		const std::size_t lastStart = n - kMatchFindLimit;
		std::size_t ip = 0;
		while (ip <= lastStart) {
			const std::uint32_t sequence = read32(base + ip);
			const std::uint32_t h = hashOf(sequence);
			const std::int64_t candidate = table[h];
			table[h] = static_cast<std::int64_t>(ip);
			if (candidate < 0 || ip - static_cast<std::size_t>(candidate) > kMaxOffset || read32(base + candidate) != sequence) {
				++ip;
				continue;
			}
			const std::size_t ref = static_cast<std::size_t>(candidate);
			std::size_t length = kMinMatch;
			while (ip + length < matchEnd && base[ref + length] == base[ip + length]) {
				++length;
			}
			appendSequence(out, base + anchor, ip - anchor, ip - ref, length);
			ip += length;
			anchor = ip;
			if (ip >= 2 && ip - 2 <= lastStart) {
				table[hashOf(read32(base + ip - 2))] = static_cast<std::int64_t>(ip - 2);
			}
		}
	}
	appendLastLiterals(out, base + anchor, n - anchor);
	if (out.size() >= n) {
		return std::nullopt;
	}
	return out;
}

std::optional<Bytes> lz4Decompress(std::span<const std::uint8_t> block, std::size_t length)
{
	// No byte of a block stands for more than 255 bytes, so a longer length allocates nothing.
	if (block.empty() || length == 0 || length / 255 > block.size()) {
		return std::nullopt;
	}
	Bytes out(length);
	std::size_t ip = 0;
	std::size_t op = 0;
	for (;;) {
		if (ip >= block.size()) {
			return std::nullopt;
		}
		const std::uint8_t token = block[ip++];
		std::size_t literals = token >> 4;
		if (literals == 15 && !readLength(block, ip, literals, length)) {
			return std::nullopt;
		}
		if (literals > block.size() - ip || literals > length - op) {
			return std::nullopt;
		}
		std::memcpy(out.data() + op, block.data() + ip, literals);
		ip += literals;
		op += literals;
		if (ip == block.size()) {
			break;
		}
		if (block.size() - ip < 2) {
			return std::nullopt;
		}
		const std::size_t offset = static_cast<std::size_t>(block[ip]) | (static_cast<std::size_t>(block[ip + 1]) << 8);
		ip += 2;
		if (offset == 0 || offset > op) {
			return std::nullopt;
		}
		std::size_t match = token & 0x0F;
		if (match == 15 && !readLength(block, ip, match, length)) {
			return std::nullopt;
		}
		match += kMinMatch;
		if (match > length - op) {
			return std::nullopt;
		}
		// Byte by byte: a match may overlap the bytes it produces.
		for (std::size_t i = 0; i < match; ++i, ++op) {
			out[op] = out[op - offset];
		}
	}
	if (op != length) {
		return std::nullopt;
	}
	return out;
}

Bytes envelopeCompress(std::span<const std::uint8_t> data, Compression compression, std::size_t minimumLength)
{
	const Bytes original(data.begin(), data.end());
	if (data.size() < minimumLength || data.empty() || compression == Compression::None || isLossy(compression)) {
		return original;
	}
	std::optional<Bytes> packed;
	if (compression == Compression::LZ4) {
		packed = lz4Compress(data);
	} else if (data.size() <= static_cast<std::size_t>(INT_MAX)) {
		if (std::shared_ptr<const ImageCodec> codec = ImageCodecs::find(compression)) {
			packed = codec->encode(byteGeometry(data.size()), data, 1.0f);
		}
	}
	if (!packed || packed->size() >= data.size()) {
		return original;
	}
	Bytes out;
	out.reserve(kEnvelopeHeaderLength + packed->size());
	ByteWriter w(out);
	w.raw(std::string_view(kEnvelopeSignature, sizeof kEnvelopeSignature));
	w.u8(kEnvelopeVersion);
	w.u8(static_cast<std::uint8_t>(compression));
	const std::uint64_t length = data.size();
	w.u32(static_cast<std::uint32_t>(length & 0xFFFFFFFFu));
	w.u32(static_cast<std::uint32_t>(length >> 32));
	out.insert(out.end(), packed->begin(), packed->end());
	return out;
}

Error envelopeDecompress(std::span<const std::uint8_t> data, Bytes& out)
{
	if (data.size() < kEnvelopeHeaderLength || std::memcmp(data.data(), kEnvelopeSignature, sizeof kEnvelopeSignature) != 0) {
		out.assign(data.begin(), data.end());
		return Error::none();
	}
	ByteReader r(data.subspan(sizeof kEnvelopeSignature));
	std::uint8_t version = 0;
	std::uint8_t codec = 0;
	std::uint32_t lo = 0;
	std::uint32_t hi = 0;
	r.u8(version);
	r.u8(codec);
	r.u32(lo);
	r.u32(hi);
	if (version != kEnvelopeVersion) {
		return Error::make(ErrorCode::Codec, "Unsupported compression envelope version").with("version", std::to_string(version));
	}
	const std::uint64_t length = static_cast<std::uint64_t>(lo) | (static_cast<std::uint64_t>(hi) << 32);
	const auto compression = static_cast<Compression>(codec);
	const std::span<const std::uint8_t> payload = data.subspan(kEnvelopeHeaderLength);
	std::optional<Bytes> restored;
	if (compression == Compression::LZ4) {
		restored = lz4Decompress(payload, static_cast<std::size_t>(length));
	} else if (length <= static_cast<std::uint64_t>(INT_MAX)) {
		// The envelope holds lossless data only, so a lossy codec never decodes one.
		std::shared_ptr<const ImageCodec> decoder = isLossy(compression) ? nullptr : ImageCodecs::find(compression);
		if (decoder) {
			restored = decoder->decode(byteGeometry(static_cast<std::size_t>(length)), payload);
		} else {
			return Error::make(ErrorCode::Unsupported, "No codec decodes the compression envelope").with("codec", std::string(toString(compression)));
		}
	}
	if (!restored || restored->size() != length) {
		return Error::make(ErrorCode::Codec, "Corrupt compression envelope payload");
	}
	out = std::move(*restored);
	return Error::none();
}

OFXGRIP_NAMESPACE_END
