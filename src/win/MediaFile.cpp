// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Small pictures from an image file through the Imaging Component, and from a movie file through Media
// Foundation, for MediaFile.hpp. Media Foundation is opened at run time: an N edition of Windows lacks it,
// and a linked library would keep the plug-in from loading there.
#include <ofxgrip/core/MediaFile.hpp>
#include <ofxgrip/core/Value.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using Microsoft::WRL::ComPtr;

/*! COM for the calling thread. A thread that already chose an apartment keeps it. */
class ComScope {
public:
	ComScope() noexcept : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
	~ComScope()
	{
		if (SUCCEEDED(result_)) {
			CoUninitialize();
		}
	}
	ComScope(const ComScope&) = delete;
	ComScope& operator=(const ComScope&) = delete;
	bool usable() const noexcept { return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE; }

private:
	HRESULT result_;
};

struct PictureSize {
	int width{0};
	int height{0};
};

/*! A size scaled to a longest side. It never grows. */
PictureSize fitted(UINT width, UINT height, int longestSide) noexcept
{
	const UINT longest = std::max(width, height);
	const double scale = longest > static_cast<UINT>(longestSide) ? static_cast<double>(longestSide) / longest : 1.0;
	return {std::max(1, static_cast<int>(std::lround(width * scale))), std::max(1, static_cast<int>(std::lround(height * scale)))};
}

ImageBuffer blankPicture(const PictureSize& size)
{
	ImageDesc desc;
	desc.bounds = {0, 0, size.width, size.height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::UInt8;
	desc.components = Components::RGBA;
	return ImageBuffer(desc);
}

/*! The turn that puts a photo upright, from its EXIF orientation. */
WICBitmapTransformOptions uprightTurn(IWICBitmapFrameDecode& frame)
{
	ComPtr<IWICMetadataQueryReader> metadata;
	PROPVARIANT value;
	PropVariantInit(&value);
	USHORT orientation = 1;
	if (SUCCEEDED(frame.GetMetadataQueryReader(metadata.GetAddressOf())) && SUCCEEDED(metadata->GetMetadataByName(L"System.Photo.Orientation", &value)) && value.vt == VT_UI2) {
		orientation = value.uiVal;
	}
	PropVariantClear(&value);
	switch (orientation) {
	case 2: return WICBitmapTransformFlipHorizontal;
	case 3: return WICBitmapTransformRotate180;
	case 4: return WICBitmapTransformFlipVertical;
	case 5: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
	case 6: return WICBitmapTransformRotate90;
	case 7: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
	case 8: return WICBitmapTransformRotate270;
	default: return WICBitmapTransformRotate0;
	}
}

// ---- Media Foundation ---------------------------------------------------------------------------

/*! The functions of Media Foundation. The libraries stay loaded: their threads can outlive a reader. */
struct MediaFoundation {
	decltype(&::MFStartup) startup{nullptr};
	decltype(&::MFShutdown) shutdown{nullptr};
	decltype(&::MFCreateAttributes) createAttributes{nullptr};
	decltype(&::MFCreateMediaType) createMediaType{nullptr};
	decltype(&::MFCreateSourceReaderFromURL) createReader{nullptr};

	MediaFoundation() noexcept
	{
		const HMODULE platform = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		const HMODULE reading = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (platform == nullptr || reading == nullptr) {
			return;
		}
		find(platform, "MFStartup", startup);
		find(platform, "MFShutdown", shutdown);
		find(platform, "MFCreateAttributes", createAttributes);
		find(platform, "MFCreateMediaType", createMediaType);
		find(reading, "MFCreateSourceReaderFromURL", createReader);
	}
	bool usable() const noexcept { return startup != nullptr && shutdown != nullptr && createAttributes != nullptr && createMediaType != nullptr && createReader != nullptr; }

	static const MediaFoundation& shared()
	{
		static const MediaFoundation functions;
		return functions;
	}

private:
	template <typename Function>
	static void find(HMODULE library, const char* name, Function& out) noexcept
	{
		out = reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(library, name)));
	}
};

constexpr double kTicksPerSecond = 1e7;
constexpr DWORD kVideo = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);

class WindowsMovie final : public MovieReader {
public:
	~WindowsMovie() override
	{
		sample_.Reset();
		reader_.Reset();
		if (started_) {
			MediaFoundation::shared().shutdown();
		}
	}

	bool open(const std::filesystem::path& file, int longestSide)
	{
		const MediaFoundation& media = MediaFoundation::shared();
		if (!com_.usable() || !media.usable() || FAILED(media.startup(MF_VERSION, MFSTARTUP_LITE))) {
			return false;
		}
		started_ = true;
		longestSide_ = longestSide;
		ComPtr<IMFAttributes> attributes;
		ComPtr<IMFMediaType> wanted;
		// The processing converts every decoder's output to RGB.
		if (FAILED(media.createAttributes(attributes.GetAddressOf(), 1)) || FAILED(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE)) ||
		    FAILED(media.createReader(file.c_str(), attributes.Get(), reader_.GetAddressOf()))) {
			return false;
		}
		reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
		if (FAILED(reader_->SetStreamSelection(kVideo, TRUE)) || FAILED(media.createMediaType(wanted.GetAddressOf())) || FAILED(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
		    FAILED(wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) || FAILED(reader_->SetCurrentMediaType(kVideo, nullptr, wanted.Get())) || !readLayout()) {
			return false;
		}
		PROPVARIANT length;
		PropVariantInit(&length);
		if (SUCCEEDED(reader_->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &length)) && length.vt == VT_UI8) {
			duration_ = static_cast<double>(length.uhVal.QuadPart) / kTicksPerSecond;
		}
		PropVariantClear(&length);
		return true;
	}

	double duration() const noexcept override { return duration_; }

	std::optional<ImageBuffer> pictureAt(double seconds) override
	{
		const auto wanted = static_cast<LONGLONG>(std::llround(std::max(0.0, seconds) * kTicksPerSecond));
		if (sample_ == nullptr || wanted < shownFrom_) {
			PROPVARIANT position;
			PropVariantInit(&position);
			position.vt = VT_I8;
			position.hVal.QuadPart = wanted;
			sample_.Reset();
			next_.Reset();
			if (FAILED(reader_->SetCurrentPosition(GUID_NULL, position))) {
				return std::nullopt;
			}
			ended_ = false;
			// A seek lands on the key frame at or before the time.
			if (!read(sample_, shownFrom_)) {
				return std::nullopt;
			}
			if (!read(next_, nextFrom_)) {
				ended_ = true;
			}
		}
		while (!ended_ && nextFrom_ <= wanted) {
			sample_ = std::move(next_);
			shownFrom_ = nextFrom_;
			ended_ = !read(next_, nextFrom_);
		}
		return picture();
	}

private:
	/*! Reads the size, the stride, and the shown part of the frames. */
	bool readLayout()
	{
		ComPtr<IMFMediaType> type;
		if (FAILED(reader_->GetCurrentMediaType(kVideo, type.ReleaseAndGetAddressOf()))) {
			return false;
		}
		UINT64 size = 0;
		if (FAILED(type->GetUINT64(MF_MT_FRAME_SIZE, &size))) {
			return false;
		}
		width_ = static_cast<UINT32>(size >> 32);
		height_ = static_cast<UINT32>(size);
		UINT32 stride = 0;
		stride_ = SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) ? static_cast<LONG>(static_cast<INT32>(stride)) : static_cast<LONG>(width_ * 4);
		left_ = 0;
		top_ = 0;
		shownWidth_ = width_;
		shownHeight_ = height_;
		MFVideoArea area{};
		if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof area, nullptr)) && area.Area.cx > 0 && area.Area.cy > 0 && area.OffsetX.value >= 0 && area.OffsetY.value >= 0 &&
		    static_cast<UINT32>(area.OffsetX.value + area.Area.cx) <= width_ && static_cast<UINT32>(area.OffsetY.value + area.Area.cy) <= height_) {
			left_ = static_cast<UINT32>(area.OffsetX.value);
			top_ = static_cast<UINT32>(area.OffsetY.value);
			shownWidth_ = static_cast<UINT32>(area.Area.cx);
			shownHeight_ = static_cast<UINT32>(area.Area.cy);
		}
		return width_ > 0 && height_ > 0 && stride_ != 0;
	}

	bool read(ComPtr<IMFSample>& out, LONGLONG& from)
	{
		// A reader may answer without a sample a few times, for example after a change of format.
		for (int attempt = 0; attempt < 64; ++attempt) {
			DWORD flags = 0;
			LONGLONG time = 0;
			ComPtr<IMFSample> sample;
			if (FAILED(reader_->ReadSample(kVideo, 0, nullptr, &flags, &time, sample.GetAddressOf())) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)) != 0) {
				return false;
			}
			if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0 && !readLayout()) {
				return false;
			}
			if (sample != nullptr) {
				out = std::move(sample);
				from = time;
				return true;
			}
		}
		return false;
	}

	/*! The current sample, scaled down. */
	std::optional<ImageBuffer> picture() const
	{
		ComPtr<IMFMediaBuffer> buffer;
		BYTE* bytes = nullptr;
		DWORD length = 0;
		if (sample_ == nullptr || FAILED(sample_->ConvertToContiguousBuffer(buffer.GetAddressOf())) || FAILED(buffer->Lock(&bytes, nullptr, &length))) {
			return std::nullopt;
		}
		std::optional<ImageBuffer> out;
		const auto rowBytes = static_cast<std::size_t>(std::abs(stride_));
		if (rowBytes >= std::size_t{width_} * 4 && length >= rowBytes * (height_ - 1) + std::size_t{width_} * 4) {
			const PictureSize size = fitted(shownWidth_, shownHeight_, longestSide_);
			out = blankPicture(size);
			for (int y = 0; y < size.height; ++y) {
				// The picture's bottom row comes first. A negative stride stores the frame's bottom row first too.
				const UINT32 fromTop = static_cast<UINT32>(size.height - 1 - y);
				const UINT32 low = top_ + static_cast<UINT32>(std::uint64_t{fromTop} * shownHeight_ / static_cast<UINT32>(size.height));
				const UINT32 high = std::max(low + 1, top_ + static_cast<UINT32>((std::uint64_t{fromTop} + 1) * shownHeight_ / static_cast<UINT32>(size.height)));
				std::uint8_t* target = out->view().pixel(0, y);
				for (int x = 0; x < size.width; ++x, target += 4) {
					const UINT32 first = left_ + static_cast<UINT32>(std::uint64_t{static_cast<UINT32>(x)} * shownWidth_ / static_cast<UINT32>(size.width));
					const UINT32 last = std::max(first + 1, left_ + static_cast<UINT32>((std::uint64_t{static_cast<UINT32>(x)} + 1) * shownWidth_ / static_cast<UINT32>(size.width)));
					std::uint64_t sum[3] = {};
					for (UINT32 row = low; row < high; ++row) {
						const UINT32 stored = stride_ > 0 ? row : height_ - 1 - row;
						const BYTE* from = bytes + stored * rowBytes + std::size_t{first} * 4;
						for (UINT32 column = first; column < last; ++column, from += 4) {
							sum[0] += from[2];
							sum[1] += from[1];
							sum[2] += from[0];
						}
					}
					const std::uint64_t count = std::uint64_t{high - low} * (last - first);
					for (int c = 0; c < 3; ++c) {
						target[c] = static_cast<std::uint8_t>((sum[c] + count / 2) / count);
					}
					target[3] = 255;
				}
			}
		}
		buffer->Unlock();
		return out;
	}

	/*! First, so that COM ends last. */
	ComScope com_;
	bool started_{false};
	int longestSide_{0};
	double duration_{0};
	ComPtr<IMFSourceReader> reader_;
	UINT32 width_{0};
	UINT32 height_{0};
	LONG stride_{0};
	UINT32 left_{0};
	UINT32 top_{0};
	UINT32 shownWidth_{0};
	UINT32 shownHeight_{0};
	/*! The shown sample and the one after it, which tells when the first ends. */
	ComPtr<IMFSample> sample_;
	ComPtr<IMFSample> next_;
	LONGLONG shownFrom_{0};
	LONGLONG nextFrom_{0};
	bool ended_{false};
};

}  // namespace

std::optional<ImageBuffer> readImageFile(const std::filesystem::path& file, int longestSide)
{
	const ComScope com;
	ComPtr<IWICImagingFactory> factory;
	ComPtr<IWICBitmapDecoder> decoder;
	ComPtr<IWICBitmapFrameDecode> frame;
	if (longestSide <= 0 || !com.usable() || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()))) ||
	    FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf())) || FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) {
		return std::nullopt;
	}
	UINT width = 0;
	UINT height = 0;
	ComPtr<IWICFormatConverter> converter;
	ComPtr<IWICBitmapScaler> scaler;
	ComPtr<IWICBitmap> scaled;
	ComPtr<IWICBitmapFlipRotator> turned;
	ComPtr<IWICFormatConverter> ordered;
	if (FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0) {
		return std::nullopt;
	}
	const PictureSize reduced = fitted(width, height, longestSide);
	// Premultiplied before the scaling, so a transparent pixel adds no color.
	if (FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) || FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
	    FAILED(factory->CreateBitmapScaler(scaler.GetAddressOf())) || FAILED(scaler->Initialize(converter.Get(), static_cast<UINT>(reduced.width), static_cast<UINT>(reduced.height), WICBitmapInterpolationModeFant)) ||
	    FAILED(factory->CreateBitmapFromSource(scaler.Get(), WICBitmapCacheOnLoad, scaled.GetAddressOf())) || FAILED(factory->CreateBitmapFlipRotator(turned.GetAddressOf())) ||
	    FAILED(turned->Initialize(scaled.Get(), uprightTurn(*frame.Get()))) || FAILED(turned->GetSize(&width, &height)) ||
	    // The steps before choose their own format, so the order of the channels is set last.
	    FAILED(factory->CreateFormatConverter(ordered.GetAddressOf())) || FAILED(ordered->Initialize(turned.Get(), GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
		return std::nullopt;
	}
	ImageBuffer picture = blankPicture({static_cast<int>(width), static_cast<int>(height)});
	const std::size_t rowBytes = picture.rowBytes();
	Bytes rows(rowBytes * height);
	if (FAILED(ordered->CopyPixels(nullptr, static_cast<UINT>(rowBytes), static_cast<UINT>(rows.size()), rows.data()))) {
		return std::nullopt;
	}
	// The Imaging Component stores the top row first.
	for (std::size_t y = 0; y < height; ++y) {
		std::memcpy(picture.bytes().data() + y * rowBytes, rows.data() + (height - 1 - y) * rowBytes, rowBytes);
	}
	return picture;
}

std::unique_ptr<MovieReader> openMovieFile(const std::filesystem::path& file, int longestSide)
{
	auto movie = std::make_unique<WindowsMovie>();
	if (longestSide <= 0 || !movie->open(file, longestSide)) {
		return nullptr;
	}
	return movie;
}

OFXGRIP_NAMESPACE_END
