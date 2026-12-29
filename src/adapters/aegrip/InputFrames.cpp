// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "InputFrames.hpp"

#include <ofxgrip/adapters/aegrip/PixelF.hpp>
#include <ofxgrip/core/Inference.hpp>
#include <ofxgrip/ofx/api/Names.hpp>

#include <algorithm>
#include <cstring>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

class HostProgress final : public ProgressDialog {
public:
	HostProgress(HostInstance& host, const std::string& title) : host_(host) { static_cast<void>(host_.feedback().progressStart(title)); }
	~HostProgress() override { static_cast<void>(host_.feedback().progressEnd()); }
	bool update(double fraction) override
	{
		// The suite tells of the user's cancel in its answer, and some hosts through the abort function.
		const Suites& suites = host_.suites();
		const double done = std::clamp(fraction, 0.0, 1.0);
		OfxStatus answer = kOfxStatOK;
		if (suites.progressV2 != nullptr && suites.progressV2->progressUpdate != nullptr) {
			answer = suites.progressV2->progressUpdate(host_.handle(), done);
		} else if (suites.progressV1 != nullptr && suites.progressV1->progressUpdate != nullptr) {
			answer = suites.progressV1->progressUpdate(host_.handle(), done);
		}
		return answer != kOfxStatReplyNo && !host_.feedback().abortRequested();
	}

private:
	HostInstance& host_;
};

void makeStraight(const ImageView& image)
{
	for (int y = image.desc.bounds.y1; y < image.desc.bounds.y2; ++y) {
		std::uint8_t* row = image.pixel(image.desc.bounds.x1, y);
		for (int x = 0; x < image.desc.bounds.width(); ++x, row += sizeof(PixelF)) {
			PixelF pixel;
			std::memcpy(&pixel, row, sizeof pixel);
			pixel = pixel.straight();
			std::memcpy(row, &pixel, sizeof pixel);
		}
	}
}

}  // namespace

Error readInputFrame(ImageEffect& effect, Time time, const InputUse& use)
{
	HostInstance& host = effect.host();
	const Suites& suites = host.suites();
	const OfxImageClipHandle clip = host.clipHandle(kClipSource);
	const auto missing = [time] { return Error::make(ErrorCode::HostCall, "The application gave no picture of the layer.").with("time", std::to_string(time)); };
	if (clip == nullptr) {
		return missing();
	}
	ImageBuffer straight;
	{
		HostImage image{&suites, nullptr};
		OfxPropertySetHandle fetched = nullptr;
		{
			const EffectLock::HostCall waiting(host.effectLock());
			if (suites.imageEffect->clipGetImage(clip, time, nullptr, &fetched) != kOfxStatOK || fetched == nullptr) {
				return missing();
			}
		}
		image.handle = fetched;
		ImageView view;
		GpuImage gpu;
		if (!readHostImage(PropertySet(suites.property, fetched), RenderArgs{}, false, view, gpu) || !view.valid()) {
			return missing();
		}
		ImageDesc desc = view.desc;
		desc.depth = BitDepth::Float;
		desc.components = Components::RGBA;
		desc.premultiplication = Premultiplication::Unpremultiplied;
		straight = ImageBuffer(desc);
		if (Error error = convertInferenceImage(view, straight.view(), desc.bounds)) {
			return error;
		}
		if (view.desc.premultiplication == Premultiplication::Premultiplied) {
			makeStraight(straight.view());
		}
	}
	return use(straight.view());
}

std::unique_ptr<ProgressDialog> newProgressDialog(ImageEffect& effect, const std::string& title)
{
	return std::make_unique<HostProgress>(effect.host(), title);
}

OFXGRIP_AEGRIP_NAMESPACE_END
