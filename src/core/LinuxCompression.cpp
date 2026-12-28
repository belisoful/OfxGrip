// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
//
// zlib and liblzma on Linux, opened at run time so a plug-in never depends on them. Their
// interfaces are declared here, so the build needs neither header. The formats are the ones the
// Compression library writes on the Mac, so a payload made on one decodes on the other.
#include "SystemImageCodecs.hpp"

#if defined(__linux__)

#include <dlfcn.h>

#include <climits>
#include <cstdint>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// zlib 1.2's z_stream. The layout is part of zlib's ABI; deflateInit2_ checks its size.
struct ZStream {
	const unsigned char* nextIn;
	unsigned availIn;
	unsigned long totalIn;
	unsigned char* nextOut;
	unsigned availOut;
	unsigned long totalOut;
	const char* message;
	void* state;
	void* allocate;
	void* release;
	void* opaque;
	int dataType;
	unsigned long adler;
	unsigned long reserved;
};
constexpr int kZOk = 0;
constexpr int kZStreamEnd = 1;
constexpr int kZFinish = 4;
constexpr int kZDeflated = 8;
constexpr int kZDefaultStrategy = 0;
constexpr int kRawWindowBits = -15;

struct Zlib {
	const char* (*version)(){nullptr};
	int (*deflateInit2)(ZStream*, int, int, int, int, int, const char*, int){nullptr};
	int (*deflate)(ZStream*, int){nullptr};
	int (*deflateEnd)(ZStream*){nullptr};
	int (*inflateInit2)(ZStream*, int, const char*, int){nullptr};
	int (*inflate)(ZStream*, int){nullptr};
	int (*inflateEnd)(ZStream*){nullptr};
	bool complete() const noexcept { return version != nullptr && deflateInit2 != nullptr && deflate != nullptr && deflateEnd != nullptr && inflateInit2 != nullptr && inflate != nullptr && inflateEnd != nullptr; }
};

constexpr std::uint32_t kXzPreset = 6;
// The Compression library writes xz with no integrity check, and so does OfxGrip.
constexpr int kXzCheckNone = 0;
constexpr int kLzmaOk = 0;

struct Lzma {
	int (*easyBufferEncode)(std::uint32_t, int, const void*, const std::uint8_t*, std::size_t, std::uint8_t*, std::size_t*, std::size_t){nullptr};
	int (*streamBufferDecode)(std::uint64_t*, std::uint32_t, const void*, const std::uint8_t*, std::size_t*, std::size_t, std::uint8_t*, std::size_t*, std::size_t){nullptr};
	bool complete() const noexcept { return easyBufferEncode != nullptr && streamBufferDecode != nullptr; }
};

template <typename F>
void bind(void* library, const char* name, F& out)
{
	out = reinterpret_cast<F>(dlsym(library, name));
}

// The libraries stay open for the life of the process.
const Zlib& zlib()
{
	static const Zlib table = []() {
		Zlib z;
		void* library = dlopen("libz.so.1", RTLD_NOW | RTLD_LOCAL);
		if (library == nullptr) {
			return z;
		}
		bind(library, "zlibVersion", z.version);
		bind(library, "deflateInit2_", z.deflateInit2);
		bind(library, "deflate", z.deflate);
		bind(library, "deflateEnd", z.deflateEnd);
		bind(library, "inflateInit2_", z.inflateInit2);
		bind(library, "inflate", z.inflate);
		bind(library, "inflateEnd", z.inflateEnd);
		return z.complete() ? z : Zlib{};
	}();
	return table;
}

const Lzma& lzma()
{
	static const Lzma table = []() {
		Lzma l;
		void* library = dlopen("liblzma.so.5", RTLD_NOW | RTLD_LOCAL);
		if (library == nullptr) {
			return l;
		}
		bind(library, "lzma_easy_buffer_encode", l.easyBufferEncode);
		bind(library, "lzma_stream_buffer_decode", l.streamBufferDecode);
		return l.complete() ? l : Lzma{};
	}();
	return table;
}

}  // namespace

bool linuxZlibAvailable() noexcept
{
	return zlib().complete();
}

bool linuxLzmaAvailable() noexcept
{
	return lzma().complete();
}

std::optional<Bytes> linuxDeflate(std::span<const std::uint8_t> data)
{
	const Zlib& z = zlib();
	if (!z.complete() || data.empty() || data.size() > UINT_MAX) {
		return std::nullopt;
	}
	ZStream stream{};
	if (z.deflateInit2(&stream, 5, kZDeflated, kRawWindowBits, 8, kZDefaultStrategy, z.version(), static_cast<int>(sizeof(ZStream))) != kZOk) {
		return std::nullopt;
	}
	Bytes out(data.size());
	stream.nextIn = data.data();
	stream.availIn = static_cast<unsigned>(data.size());
	stream.nextOut = out.data();
	stream.availOut = static_cast<unsigned>(out.size());
	const int result = z.deflate(&stream, kZFinish);
	const std::size_t written = static_cast<std::size_t>(stream.totalOut);
	z.deflateEnd(&stream);
	// Output that fills the buffer is no smaller than the input.
	if (result != kZStreamEnd || written >= data.size()) {
		return std::nullopt;
	}
	out.resize(written);
	return out;
}

std::optional<Bytes> linuxInflate(std::span<const std::uint8_t> block, std::size_t length)
{
	const Zlib& z = zlib();
	// DEFLATE expands a byte to at most 1032, so a longer length allocates nothing.
	if (!z.complete() || block.empty() || length == 0 || length / 1032 > block.size() || block.size() > UINT_MAX || length >= UINT_MAX) {
		return std::nullopt;
	}
	ZStream stream{};
	if (z.inflateInit2(&stream, kRawWindowBits, z.version(), static_cast<int>(sizeof(ZStream))) != kZOk) {
		return std::nullopt;
	}
	// One spare byte: a block that holds more than `length` fills it, and the count shows it.
	Bytes out(length + 1);
	stream.nextIn = block.data();
	stream.availIn = static_cast<unsigned>(block.size());
	stream.nextOut = out.data();
	stream.availOut = static_cast<unsigned>(out.size());
	const int result = z.inflate(&stream, kZFinish);
	const std::size_t written = static_cast<std::size_t>(stream.totalOut);
	z.inflateEnd(&stream);
	if (result != kZStreamEnd || written != length) {
		return std::nullopt;
	}
	out.resize(length);
	return out;
}

std::optional<Bytes> linuxXzCompress(std::span<const std::uint8_t> data)
{
	const Lzma& l = lzma();
	if (!l.complete() || data.empty()) {
		return std::nullopt;
	}
	Bytes out(data.size());
	std::size_t written = 0;
	if (l.easyBufferEncode(kXzPreset, kXzCheckNone, nullptr, data.data(), data.size(), out.data(), &written, out.size()) != kLzmaOk || written >= data.size()) {
		return std::nullopt;
	}
	out.resize(written);
	return out;
}

std::optional<Bytes> linuxXzDecompress(std::span<const std::uint8_t> block, std::size_t length)
{
	const Lzma& l = lzma();
	if (!l.complete() || block.empty() || length == 0) {
		return std::nullopt;
	}
	Bytes out(length + 1);
	std::uint64_t memoryLimit = UINT64_MAX;
	std::size_t read = 0;
	std::size_t written = 0;
	if (l.streamBufferDecode(&memoryLimit, 0, nullptr, block.data(), &read, block.size(), out.data(), &written, out.size()) != kLzmaOk || written != length) {
		return std::nullopt;
	}
	out.resize(length);
	return out;
}

OFXGRIP_NAMESPACE_END

#endif
