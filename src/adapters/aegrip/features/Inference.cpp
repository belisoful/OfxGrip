// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Inference.hpp>

#include "../EffectAdapter.hpp"
#include "PremultipliedFrame.hpp"

#include <ofxgrip/adapters/aegrip/SystemServices.hpp>

#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! The request that asks for a layer's extent and no pixels counts from here. */
constexpr int kFirstProbe = 1'000'000;

/*! What `preRender` keeps for `GeneratedClips::file`. */
struct ShownClip {
	std::filesystem::path file;
};

}  // namespace

// ---- a frame at a time -----------------------------------------------------------------------------------

Inference::Inference(std::shared_ptr<PathService> paths, InferenceSettings settings) : paths_(std::move(paths)), settings_(settings) {}

LayerExtent Inference::request(PreRender& pre, LayerRequest name)
{
	const LayerExtent extent = pre.request({kFirstProbe + name.number}, {});
	const LayerExtent whole = pre.request(name, extent.largest);
	pre.resultFrom(name);
	return whole;
}

LayerExtent Inference::request(PreRender& pre, LayerRequest name, const InferenceBackend& backend)
{
	dependsOn(pre, backend);
	return request(pre, name);
}

void Inference::dependsOn(PreRender& pre, const InferenceBackend& backend)
{
	pre.dependsOn([&backend](ByteWriter& writer) { writer.u8(backend.isReady() ? 1 : 0); });
}

std::shared_ptr<InferencePass> Inference::pass(const std::string& instanceId) const
{
	return passes_.of(instanceId, [this] {
		auto pass = std::make_shared<InferencePass>();
		pass->setCacheEnabled(settings_.cachesFrames);
		pass->setDiskCacheLimit(settings_.diskCacheLimit);
		return pass;
	});
}

Error Inference::render(const RenderFrame& frame, InferenceFrame asked) const
{
	if (frame.isGpu()) {
		return Error::make(ErrorCode::Unsupported, "The effect failed.", "a model renders CPU frames");
	}
	if (asked.backend == nullptr) {
		return Error::make(ErrorCode::InvalidParameter, "The effect failed.", "the frame names no model");
	}
	const bool ready = asked.backend->isReady();
	if (asked.source && (!ready || frame.layer(*asked.source).empty())) {
		return frame.copy(*asked.source);
	}
	// The model's image covers the whole frame, and a host can ask for a tile of it.
	return renderPremultiplied(frame, asked.source, frame.grid().toPixels(frame.snapshot().largestResult()), [&](ofxgrip::RenderFrame& native) {
		if (!ready) {
			return Error::none();
		}
		const ofxgrip::InputImage* source = native.source();
		InferencePass::Run run;
		run.backend = asked.backend;
		run.window = frame.grid().toPixels(frame.area());
		run.signature = InferencePass::signature(native.snapshot, *asked.backend, asked.parameters) + InferencePass::inputsSignature(asked.inputs);
		run.source = source == nullptr ? ImageView{} : source->view;
		run.parameters = std::move(asked.parameters);
		run.outputName = std::move(asked.outputName);
		run.build = [&](InferenceRequest& request) {
			request.inputs = std::move(asked.inputs);
			return source == nullptr ? Error::none() : InferencePass::copying(source->view, asked.inputName)(request);
		};
		// The run can end after this effect, so its log is the plug-in's.
		return pass(frame.snapshot().instanceId())->render(native, std::move(run), systemLog(), *paths_);
	});
}

// ---- a whole clip ----------------------------------------------------------------------------------------

struct GeneratedClips::Applied : AppliedComponents<InferenceClip> {};

/*! The clip of one applied effect. */
class GeneratedClips::Keeper final : public Component {
public:
	Keeper(Applied& applied, Observer observer) : applied_(applied), observer_(std::move(observer)) {}
	Error created(ImageEffect& effect) override
	{
		const std::shared_ptr<const InstanceIds> ids = static_cast<EffectAdapter&>(effect).ids();
		clip_ = std::make_shared<InferenceClip>([ids, observer = observer_](InferenceClipState state) {
			if (observer) {
				observer(ids->current(), state);
			}
		});
		clip_->restore(effect.host().state());
		asked_ = clip_->path();
		applied_.add(ids, clip_);
		return Error::none();
	}
	void destroyed(ImageEffect&) noexcept override { applied_.remove(clip_); }
	Error flush(ImageEffect& effect) override { return clip_->save(effect.host().state()); }
	Error syncPrivateData(ImageEffect& effect) override { return flush(effect); }
	/*! A render writes no state. It asks for the sync that saves a clip whose run has ended. */
	Error rendered(ImageEffect& effect, ofxgrip::RenderFrame&) override
	{
		std::filesystem::path clip = clip_->path();
		bool moved = false;
		{
			const std::lock_guard lock(mutex_);
			moved = clip != asked_;
			asked_ = std::move(clip);
		}
		if (moved) {
			effect.host().requestSync();
		}
		return Error::none();
	}

private:
	Applied& applied_;
	const Observer observer_;
	std::shared_ptr<InferenceClip> clip_;
	std::mutex mutex_;
	std::filesystem::path asked_;
};

GeneratedClips::GeneratedClips(Observer observer) : observer_(std::move(observer)), applied_(std::make_unique<Applied>()) {}

GeneratedClips::~GeneratedClips() = default;

void GeneratedClips::setup(EffectDescriptor& descriptor)
{
	// The file is a movie.
	descriptor.variesOverTime = true;
	descriptor.components.push_back([this](ContextDescriptor& context) { static_cast<void>(context.add<Keeper>(*applied_, observer_)); });
}

std::shared_ptr<InferenceClip> GeneratedClips::clip(const std::string& instanceId) const
{
	return applied_->find(instanceId);
}

namespace {

/*! Runs work on the clip of the effect the user changes. The adapter saves the clip after the change. */
template <typename Work>
Error withClip(const GeneratedClips& clips, ParamChange& change, const Work& work)
{
	const std::shared_ptr<InferenceClip> clip = clips.clip(change.instance().id());
	if (clip == nullptr) {
		return Error::make(ErrorCode::NotFound, "The effect failed.", "no applied effect has this identifier");
	}
	work(*clip);
	return Error::none();
}

}  // namespace

Error GeneratedClips::begin(ParamChange& change, const std::shared_ptr<InferenceBackend>& backend, const std::function<InferenceRequest()>& request, std::string outputName) const
{
	return withClip(*this, change, [&](InferenceClip& clip) { clip.begin(backend, request, std::move(outputName)); });
}

Error GeneratedClips::cancel(ParamChange& change) const
{
	return withClip(*this, change, [](InferenceClip& clip) { clip.cancel(); });
}

Error GeneratedClips::reset(ParamChange& change) const
{
	return withClip(*this, change, [](InferenceClip& clip) { clip.reset(); });
}

Error GeneratedClips::preRender(PreRender& pre) const
{
	const std::shared_ptr<InferenceClip> own = clip(pre.snapshot().instanceId());
	pre.keep(ShownClip{own == nullptr ? std::filesystem::path() : own->path()});
	return Error::none();
}

const std::filesystem::path& GeneratedClips::file(const RenderSnapshot& snapshot)
{
	return snapshot.kept<ShownClip>().file;
}

OFXGRIP_AEGRIP_NAMESPACE_END
