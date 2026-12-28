// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
//
// The lossy image codecs over the Windows Imaging Component, in FxGrip's payload: a binary
// property list with the color container under "c", the alpha container under "a" when the
// image has alpha, and the containers' component depth under "d". Alpha always travels in its own
// container, so no premultiplication touches the color. A payload ImageIO wrote on a Mac decodes
// here, and a payload written here decodes on a Mac. Windows writes 8-bit containers: the system
// JPEG encoder takes nothing wider. It reads 8-bit and 16-bit ones.
#include "SystemImageCodecs.hpp"

#if defined(_WIN32)

#include <ofxgrip/core/Image.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using Microsoft::WRL::ComPtr;

constexpr int kWrittenDepth = 8;

// ---- The envelope: a flat binary property list of ASCII keys to integers and data ----------

constexpr std::string_view kBplistMagic = "bplist00";
constexpr std::size_t kBplistTrailerLength = 32;

/*! One envelope entry: an integer or a data object. */
struct EnvelopeEntry {
	std::string_view key;
	std::int64_t integer{0};
	const Bytes* data{nullptr};
};

void appendBigEndian(Bytes& out, std::uint64_t value, std::size_t width)
{
	for (std::size_t i = width; i > 0; --i) {
		out.push_back(static_cast<std::uint8_t>(value >> ((i - 1) * 8)));
	}
}

/*! A marker with its count, the count following as an integer object when it exceeds 14. */
void appendMarker(Bytes& out, std::uint8_t type, std::size_t count)
{
	if (count < 15) {
		out.push_back(static_cast<std::uint8_t>(type << 4 | count));
		return;
	}
	out.push_back(static_cast<std::uint8_t>(type << 4 | 0x0F));
	const std::size_t width = count <= 0xFF ? 1 : count <= 0xFFFF ? 2 : 4;
	out.push_back(static_cast<std::uint8_t>(0x10 | (width == 1 ? 0 : width == 2 ? 1 : 2)));
	appendBigEndian(out, count, width);
}

/*! The envelope as Core Foundation writes it: the dictionary, its keys, then its values. */
Bytes writeEnvelope(const std::vector<EnvelopeEntry>& entries)
{
	Bytes out(kBplistMagic.begin(), kBplistMagic.end());
	std::vector<std::size_t> offsets;
	const std::size_t count = entries.size();
	offsets.push_back(out.size());
	appendMarker(out, 0xD, count);
	for (std::size_t i = 0; i < count; ++i) {
		out.push_back(static_cast<std::uint8_t>(1 + i));
	}
	for (std::size_t i = 0; i < count; ++i) {
		out.push_back(static_cast<std::uint8_t>(1 + count + i));
	}
	for (const EnvelopeEntry& e : entries) {
		offsets.push_back(out.size());
		appendMarker(out, 0x5, e.key.size());
		out.insert(out.end(), e.key.begin(), e.key.end());
	}
	for (const EnvelopeEntry& e : entries) {
		offsets.push_back(out.size());
		if (e.data != nullptr) {
			appendMarker(out, 0x4, e.data->size());
			out.insert(out.end(), e.data->begin(), e.data->end());
		} else {
			const auto value = static_cast<std::uint64_t>(e.integer);
			const std::uint8_t power = value <= 0xFF ? 0 : value <= 0xFFFF ? 1 : value <= 0xFFFFFFFF ? 2 : 3;
			out.push_back(static_cast<std::uint8_t>(0x10 | power));
			appendBigEndian(out, value, std::size_t{1} << power);
		}
	}
	const std::size_t tableOffset = out.size();
	const std::size_t offsetWidth = tableOffset <= 0xFF ? 1 : tableOffset <= 0xFFFF ? 2 : tableOffset <= 0xFFFFFFFF ? 4 : 8;
	for (std::size_t offset : offsets) {
		appendBigEndian(out, offset, offsetWidth);
	}
	out.insert(out.end(), 6, 0);
	out.push_back(static_cast<std::uint8_t>(offsetWidth));
	out.push_back(1);
	appendBigEndian(out, offsets.size(), 8);
	appendBigEndian(out, 0, 8);
	appendBigEndian(out, tableOffset, 8);
	return out;
}

/*! Reads the top-level dictionary of a binary property list. Only ASCII keys, integers, and
    data are kept; a value of any other kind is skipped. */
class EnvelopeReader {
public:
	explicit EnvelopeReader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

	bool read()
	{
		if (bytes_.size() < kBplistMagic.size() + kBplistTrailerLength || std::memcmp(bytes_.data(), kBplistMagic.data(), kBplistMagic.size()) != 0) {
			return false;
		}
		const std::size_t trailer = bytes_.size() - kBplistTrailerLength;
		offsetWidth_ = bytes_[trailer + 6];
		refWidth_ = bytes_[trailer + 7];
		std::uint64_t objects = 0;
		std::uint64_t top = 0;
		std::uint64_t table = 0;
		if (!validWidth(offsetWidth_) || !validWidth(refWidth_) || !bigEndian(trailer + 8, 8, objects) || !bigEndian(trailer + 16, 8, top) || !bigEndian(trailer + 24, 8, table)) {
			return false;
		}
		if (objects == 0 || top >= objects || table >= trailer || (trailer - table) / offsetWidth_ < objects) {
			return false;
		}
		objectCount_ = objects;
		tableOffset_ = static_cast<std::size_t>(table);
		std::size_t at = 0;
		if (!objectOffset(top, at) || bytes_[at] >> 4 != 0xD) {
			return false;
		}
		std::size_t count = 0;
		std::size_t content = 0;
		if (!countAt(at, count, content) || content + count * 2 * refWidth_ > trailer) {
			return false;
		}
		for (std::size_t i = 0; i < count; ++i) {
			std::uint64_t keyRef = 0;
			std::uint64_t valueRef = 0;
			if (!bigEndian(content + i * refWidth_, refWidth_, keyRef) || !bigEndian(content + (count + i) * refWidth_, refWidth_, valueRef)) {
				return false;
			}
			std::string key;
			if (!asciiString(keyRef, key)) {
				return false;
			}
			Entry entry;
			if (dataObject(valueRef, entry.data)) {
				entry.isData = true;
			} else if (!integerObject(valueRef, entry.integer)) {
				continue;
			}
			entries_.emplace_back(std::move(key), std::move(entry));
		}
		return true;
	}

	const std::span<const std::uint8_t>* data(std::string_view key) const
	{
		for (const auto& [name, entry] : entries_) {
			if (name == key && entry.isData) {
				return &entry.data;
			}
		}
		return nullptr;
	}

	bool integer(std::string_view key, std::int64_t& out) const
	{
		for (const auto& [name, entry] : entries_) {
			if (name == key && !entry.isData) {
				out = entry.integer;
				return true;
			}
		}
		return false;
	}

private:
	struct Entry {
		bool isData{false};
		std::int64_t integer{0};
		std::span<const std::uint8_t> data;
	};

	static bool validWidth(std::size_t width) noexcept { return width == 1 || width == 2 || width == 4 || width == 8; }

	bool bigEndian(std::size_t at, std::size_t width, std::uint64_t& out) const noexcept
	{
		if (at > bytes_.size() || bytes_.size() - at < width) {
			return false;
		}
		out = 0;
		for (std::size_t i = 0; i < width; ++i) {
			out = out << 8 | bytes_[at + i];
		}
		return true;
	}

	bool objectOffset(std::uint64_t ref, std::size_t& out) const noexcept
	{
		std::uint64_t offset = 0;
		if (ref >= objectCount_ || !bigEndian(tableOffset_ + static_cast<std::size_t>(ref) * offsetWidth_, offsetWidth_, offset) || offset < kBplistMagic.size() || offset >= tableOffset_) {
			return false;
		}
		out = static_cast<std::size_t>(offset);
		return true;
	}

	/*! The object's count and where its content starts, past an extended count. */
	bool countAt(std::size_t at, std::size_t& count, std::size_t& content) const noexcept
	{
		const std::uint8_t info = bytes_[at] & 0x0F;
		if (info != 0x0F) {
			count = info;
			content = at + 1;
			return true;
		}
		if (at + 1 >= tableOffset_ || bytes_[at + 1] >> 4 != 0x1) {
			return false;
		}
		const std::size_t width = std::size_t{1} << (bytes_[at + 1] & 0x0F);
		std::uint64_t value = 0;
		if (width > 8 || !bigEndian(at + 2, width, value) || value > tableOffset_) {
			return false;
		}
		count = static_cast<std::size_t>(value);
		content = at + 2 + width;
		return true;
	}

	bool sized(std::uint64_t ref, std::uint8_t type, std::span<const std::uint8_t>& out) const noexcept
	{
		std::size_t at = 0;
		std::size_t count = 0;
		std::size_t content = 0;
		if (!objectOffset(ref, at) || bytes_[at] >> 4 != type || !countAt(at, count, content) || content > tableOffset_ || tableOffset_ - content < count) {
			return false;
		}
		out = bytes_.subspan(content, count);
		return true;
	}

	bool asciiString(std::uint64_t ref, std::string& out) const
	{
		std::span<const std::uint8_t> text;
		if (!sized(ref, 0x5, text)) {
			return false;
		}
		out.assign(text.begin(), text.end());
		return true;
	}

	bool dataObject(std::uint64_t ref, std::span<const std::uint8_t>& out) const noexcept { return sized(ref, 0x4, out); }

	bool integerObject(std::uint64_t ref, std::int64_t& out) const noexcept
	{
		std::size_t at = 0;
		if (!objectOffset(ref, at) || bytes_[at] >> 4 != 0x1) {
			return false;
		}
		const std::size_t width = std::size_t{1} << (bytes_[at] & 0x0F);
		std::uint64_t value = 0;
		if (width > 8 || !bigEndian(at + 1, width, value)) {
			return false;
		}
		out = static_cast<std::int64_t>(value);
		return true;
	}

	std::span<const std::uint8_t> bytes_;
	std::size_t offsetWidth_{0};
	std::size_t refWidth_{0};
	std::uint64_t objectCount_{0};
	std::size_t tableOffset_{0};
	std::vector<std::pair<std::string, Entry>> entries_;
};

// ---- WIC ----------------------------------------------------------------------------------

/*! COM for the calling thread, for one encode or decode. A host thread that already chose an
    apartment keeps it, and WIC works in either. */
class ComScope {
public:
	ComScope() noexcept
	{
		const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		owns_ = hr == S_OK || hr == S_FALSE;
		usable_ = owns_ || hr == RPC_E_CHANGED_MODE;
	}
	~ComScope()
	{
		if (owns_) {
			CoUninitialize();
		}
	}
	ComScope(const ComScope&) = delete;
	ComScope& operator=(const ComScope&) = delete;
	bool usable() const noexcept { return usable_; }

private:
	bool owns_{false};
	bool usable_{false};
};

const GUID* containerFormatFor(Compression compression) noexcept
{
	switch (compression) {
	case Compression::JPEG: return &GUID_ContainerFormatJpeg;
	case Compression::HEIC: return &GUID_ContainerFormatHeif;
	default: return nullptr;
	}
}

ComPtr<IWICImagingFactory> imagingFactory()
{
	ComPtr<IWICImagingFactory> factory;
	if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
		return nullptr;
	}
	return factory;
}

std::uint8_t toByte(float value) noexcept
{
	return static_cast<std::uint8_t>(std::lround(clampedToUnit(value) * 255.0f));
}

/*! One container from a tightly packed 8-bit plane of 1 or 3 channels, in RGB order. */
bool encodedPlane(IWICImagingFactory& factory, Compression compression, const Bytes& plane, int width, int height, int channels, float quality, Bytes& out)
{
	const WICPixelFormatGUID source = channels == 1 ? GUID_WICPixelFormat8bppGray : GUID_WICPixelFormat24bppRGB;
	const UINT stride = static_cast<UINT>(width * channels);
	ComPtr<IWICBitmap> bitmap;
	if (FAILED(factory.CreateBitmapFromMemory(static_cast<UINT>(width), static_cast<UINT>(height), source, stride, static_cast<UINT>(plane.size()), const_cast<BYTE*>(plane.data()), &bitmap))) {
		return false;
	}
	ComPtr<IStream> stream;
	if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) {
		return false;
	}
	ComPtr<IWICBitmapEncoder> encoder;
	if (FAILED(factory.CreateEncoder(*containerFormatFor(compression), nullptr, &encoder)) || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) {
		return false;
	}
	ComPtr<IWICBitmapFrameEncode> frame;
	ComPtr<IPropertyBag2> options;
	if (FAILED(encoder->CreateNewFrame(&frame, &options))) {
		return false;
	}
	if (options) {
		PROPBAG2 option{};
		option.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
		VARIANT value;
		VariantInit(&value);
		value.vt = VT_R4;
		value.fltVal = std::clamp(quality, 0.0f, 1.0f);
		options->Write(1, &option, &value);
	}
	if (FAILED(frame->Initialize(options.Get())) || FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height)))) {
		return false;
	}
	WICPixelFormatGUID accepted = source;
	if (FAILED(frame->SetPixelFormat(&accepted))) {
		return false;
	}
	ComPtr<IWICBitmapSource> input = bitmap;
	if (accepted != source) {
		ComPtr<IWICFormatConverter> converter;
		if (FAILED(factory.CreateFormatConverter(&converter)) || FAILED(converter->Initialize(bitmap.Get(), accepted, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
			return false;
		}
		input = converter;
	}
	if (FAILED(frame->WriteSource(input.Get(), nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
		return false;
	}
	HGLOBAL memory = nullptr;
	if (FAILED(GetHGlobalFromStream(stream.Get(), &memory))) {
		return false;
	}
	STATSTG stat{};
	if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || stat.cbSize.QuadPart == 0) {
		return false;
	}
	const auto* bytes = static_cast<const std::uint8_t*>(GlobalLock(memory));
	if (bytes == nullptr) {
		return false;
	}
	out.assign(bytes, bytes + static_cast<std::size_t>(stat.cbSize.QuadPart));
	GlobalUnlock(memory);
	return true;
}

/*! A container converted to RGBA at `depth` (8 or 16) bits a component. */
bool decodedPlaneRGBA(IWICImagingFactory& factory, std::span<const std::uint8_t> container, int width, int height, int depth, Bytes& out)
{
	ComPtr<IWICStream> stream;
	if (FAILED(factory.CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(container.data()), static_cast<DWORD>(container.size())))) {
		return false;
	}
	ComPtr<IWICBitmapDecoder> decoder;
	if (FAILED(factory.CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) {
		return false;
	}
	ComPtr<IWICBitmapFrameDecode> frame;
	UINT w = 0;
	UINT h = 0;
	if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || static_cast<int>(w) != width || static_cast<int>(h) != height) {
		return false;
	}
	const WICPixelFormatGUID target = depth == 16 ? GUID_WICPixelFormat64bppRGBA : GUID_WICPixelFormat32bppRGBA;
	ComPtr<IWICFormatConverter> converter;
	if (FAILED(factory.CreateFormatConverter(&converter)) || FAILED(converter->Initialize(frame.Get(), target, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
		return false;
	}
	const UINT stride = w * 4 * static_cast<UINT>(depth / 8);
	out.assign(static_cast<std::size_t>(stride) * h, 0);
	return SUCCEEDED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(out.size()), out.data()));
}

float readPlaneComponent(const std::uint8_t* at, int depth) noexcept
{
	if (depth == 8) {
		return static_cast<float>(*at) / 255.0f;
	}
	std::uint16_t wide = 0;
	std::memcpy(&wide, at, sizeof wide);
	return static_cast<float>(wide) / 65535.0f;
}

class WicCodec final : public ImageCodec {
public:
	explicit WicCodec(Compression compression) noexcept : compression_(compression) {}
	Compression compression() const noexcept override { return compression_; }

	std::optional<Bytes> encode(const ImageGeometry& geometry, std::span<const std::uint8_t> pixels, float quality) const override
	{
		if (!geometry.valid() || pixels.size() != geometry.byteCount()) {
			return std::nullopt;
		}
		if (geometry.components == Components::XY) {
			return std::nullopt;  // A container holds one, three, or four channels.
		}
		ComScope com;
		ComPtr<IWICImagingFactory> factory = com.usable() ? imagingFactory() : nullptr;
		if (!factory) {
			return std::nullopt;
		}
		const std::size_t sourceChannels = componentCount(geometry.components);
		// An alpha-only image travels as one gray container, the color slot.
		const std::size_t colorChannels = sourceChannels >= 3 ? 3 : 1;
		const bool splitAlpha = geometry.components == Components::RGBA;
		const std::size_t count = static_cast<std::size_t>(geometry.width) * static_cast<std::size_t>(geometry.height);
		Bytes color(count * colorChannels);
		Bytes alpha(splitAlpha ? count : 0);
		const std::size_t pixelBytes = geometry.pixelBytes();
		for (std::size_t i = 0; i < count; ++i) {
			const std::uint8_t* pixel = pixels.data() + i * pixelBytes;
			for (std::size_t c = 0; c < colorChannels; ++c) {
				color[i * colorChannels + c] = toByte(readComponent(pixel, geometry.depth, c));
			}
			if (splitAlpha) {
				alpha[i] = toByte(readComponent(pixel, geometry.depth, 3));
			}
		}
		Bytes colorContainer;
		if (!encodedPlane(*factory.Get(), compression_, color, geometry.width, geometry.height, static_cast<int>(colorChannels), quality, colorContainer)) {
			return std::nullopt;
		}
		Bytes alphaContainer;
		if (splitAlpha && !encodedPlane(*factory.Get(), compression_, alpha, geometry.width, geometry.height, 1, quality, alphaContainer)) {
			return std::nullopt;
		}
		std::vector<EnvelopeEntry> entries{{"d", kWrittenDepth, nullptr}, {"c", 0, &colorContainer}};
		if (splitAlpha) {
			entries.push_back({"a", 0, &alphaContainer});
		}
		return writeEnvelope(entries);
	}

	std::optional<Bytes> decode(const ImageGeometry& geometry, std::span<const std::uint8_t> payload) const override
	{
		if (!geometry.valid()) {
			return std::nullopt;
		}
		EnvelopeReader envelope(payload);
		std::int64_t depth = 0;
		if (!envelope.read() || !envelope.integer("d", depth) || (depth != 8 && depth != 16)) {
			return std::nullopt;
		}
		const std::span<const std::uint8_t>* colorContainer = envelope.data("c");
		const std::span<const std::uint8_t>* alphaContainer = envelope.data("a");
		if (colorContainer == nullptr || colorContainer->empty()) {
			return std::nullopt;
		}
		ComScope com;
		ComPtr<IWICImagingFactory> factory = com.usable() ? imagingFactory() : nullptr;
		if (!factory) {
			return std::nullopt;
		}
		const int bits = static_cast<int>(depth);
		Bytes colorRGBA;
		Bytes alphaRGBA;
		if (!decodedPlaneRGBA(*factory.Get(), *colorContainer, geometry.width, geometry.height, bits, colorRGBA)) {
			return std::nullopt;
		}
		if (alphaContainer != nullptr && !decodedPlaneRGBA(*factory.Get(), *alphaContainer, geometry.width, geometry.height, bits, alphaRGBA)) {
			return std::nullopt;
		}
		const std::size_t unit = static_cast<std::size_t>(bits / 8);
		const std::size_t count = static_cast<std::size_t>(geometry.width) * static_cast<std::size_t>(geometry.height);
		const std::size_t channels = componentCount(geometry.components);
		const std::size_t pixelBytes = geometry.pixelBytes();
		Bytes pixels(geometry.byteCount());
		for (std::size_t i = 0; i < count; ++i) {
			const std::uint8_t* rgba = colorRGBA.data() + i * 4 * unit;
			std::uint8_t* target = pixels.data() + i * pixelBytes;
			for (std::size_t c = 0; c < channels; ++c) {
				float value = 1.0f;
				if (geometry.components == Components::Alpha || c < 3) {
					value = readPlaneComponent(rgba + c * unit, bits);
				} else if (alphaContainer != nullptr) {
					value = readPlaneComponent(alphaRGBA.data() + i * 4 * unit, bits);
				}
				writeComponent(target, geometry.depth, c, value);
			}
		}
		return pixels;
	}

private:
	Compression compression_;
};

}  // namespace

void addWicCodecs(CodecMap& codecs)
{
	// No COM call here: a provider may register a codec while its binary loads, under the loader
	// lock. An encoder the system lacks (HEIF without the HEVC Video Extensions) makes `encode`
	// return nothing, and the image is stored verbatim.
	for (Compression compression : {Compression::JPEG, Compression::HEIC}) {
		codecs[compression] = std::make_shared<WicCodec>(compression);
	}
}

OFXGRIP_NAMESPACE_END

#endif
