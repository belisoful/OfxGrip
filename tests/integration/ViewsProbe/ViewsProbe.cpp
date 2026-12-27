// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ViewsProbe.cpp
	@brief A test effect with a button for each view the plug-in's window can show.

	The effect applies the levels and then, with "Use Gradient" on, maps the brightness through the
	gradient. The window shows one view at a time: the gradient, histogram, and tracker editors, the
	live images of the render, and a web page or a video from "Address". The log states each step a
	live run checks (Docs/Testing.md).

	"Views Probe Metal", on macOS only, is the same effect with Metal frames. A Metal frame is the
	source at half brightness, and its live images are copied from the host's Metal buffers.
*/
#include <ofxgrip/core/GradientEditor.hpp>
#include <ofxgrip/core/HistogramEditor.hpp>
#include <ofxgrip/core/LiveImage.hpp>
#include <ofxgrip/core/MediaView.hpp>
#include <ofxgrip/core/TrackerOptionsEditor.hpp>
#include <ofxgrip/core/WindowExtension.hpp>
#include <ofxgrip/ofx/Plugin.hpp>
#include <ofxgrip/ofx/effect/RenderLiveImage.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>
#include <ofxgrip/ofx/effect/KernelBackends.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace {

using namespace ofxgrip;

enum : ParameterId {
	kGradientButton = 100,
	kHistogramButton,
	kTrackerButton,
	kLiveButton,
	kPageButton,
	kVideoButton,
	kToggleButton,
	kGradient = 110,
	kLevels,
	kTracker,
	kUseGradient,
	kLiveUpdate,
	kAddress,
};

constexpr std::size_t kBarCount = 64;
using Bars = std::array<std::vector<float>, HistogramLevels::kChannelCount>;

/*! A tracker with three samples, which an edit of the options must keep. */
std::string trackedText()
{
	ObjectTrackerData data;
	for (int frame : {0, 1, 2}) {
		data.setSample(frame, TrackerSample{});
	}
	return data.toText();
}

EffectManifest makeManifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.test.viewsprobe";
	m.identity.uuid = "8A3E5D27-61BC-4F09-B7D4-2C95E0A8134F";
	m.identity.name = "Views Probe";
	m.identity.shortName = "Views Probe";
	m.identity.grouping = "OfxGrip Tests";
	m.identity.description = "Shows each view of the plug-in's window.";
	m.version = Version{1, 1, 0};
	m.capabilities.supportsTiles = true;
	m.capabilities.depths = {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float};
	m.parameters.push_back(ParameterSpec::buttonParam(kGradientButton, "showGradient", "Gradient"));
	m.parameters.push_back(ParameterSpec::buttonParam(kHistogramButton, "showHistogram", "Histogram"));
	m.parameters.push_back(ParameterSpec::buttonParam(kTrackerButton, "showTracker", "Tracker"));
	m.parameters.push_back(ParameterSpec::buttonParam(kLiveButton, "showLive", "Live Images"));
	m.parameters.push_back(ParameterSpec::buttonParam(kPageButton, "showPage", "Web Page"));
	m.parameters.push_back(ParameterSpec::buttonParam(kVideoButton, "showVideo", "Video"));
	m.parameters.push_back(ParameterSpec::buttonParam(kToggleButton, "toggleGradient", "Switch Gradient"));
	m.parameters.push_back(ParameterSpec::stringParam(kAddress, "address", "Address", "https://example.com/"));
	m.parameters.push_back(ParameterSpec::boolParam(kUseGradient, "useGradient", "Use Gradient", false));
	m.parameters.push_back(ParameterSpec::boolParam(kLiveUpdate, "live", "Update while dragging", false));
	m.parameters.push_back(ParameterSpec::gradientParam(kGradient, "gradient", "Gradient"));
	m.parameters.push_back(ParameterSpec::histogramParam(kLevels, "levels", "Levels"));
	m.parameters.push_back(ParameterSpec::trackerParam(kTracker, "tracker", "Tracker", trackedText()));
	return m;
}

#if defined(__APPLE__)
EffectManifest makeMetalManifest()
{
	EffectManifest m = makeManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.test.viewsprobemetal";
	m.identity.uuid = "0D6B1C4E-9A57-4E32-8F1C-73A2B5D9E604";
	m.identity.name = "Views Probe Metal";
	m.identity.shortName = "Views Probe Metal";
	m.capabilities.metalRender = pixelStageRunsOn(GpuApi::Metal);
	return m;
}
#endif

class ViewsProbe final : public Effect {
public:
	void loadExtensions(ExtensionSystem& system) override
	{
		window_ = static_cast<WindowExtension*>(system.load(std::make_unique<WindowExtension>()));
		window_->onClosed = [this] { note("window closed"); };
	}

	Error onCreate() override
	{
		note("created with gradient " + std::to_string(read<GradientData>(kGradient).stops().size()) + " stops, levels " + (read<HistogramLevels>(kLevels) == HistogramLevels{} ? "neutral" : "changed") + ", tracker smoothing " + std::to_string(read<ObjectTrackerData>(kTracker).smoothing) + " samples " + std::to_string(read<ObjectTrackerData>(kTracker).sampleCount()));
		return Error::none();
	}

	Error onParameterClicked(ParameterId id) override
	{
		switch (id) {
		case kGradientButton: showGradient(); break;
		case kHistogramButton: showHistogram(); break;
		case kTrackerButton: showTracker(); break;
		case kLiveButton: showLiveImages(); break;
		case kPageButton: showMedia(MediaSource::page(address())); break;
		case kVideoButton: showVideo(); break;
		case kToggleButton: static_cast<void>(param(kUseGradient)->setCurrent(Value(!param(kUseGradient)->current().toBool(false)))); break;
		default: break;
		}
		return Error::none();
	}

	/*! The host's undo, a reset, or a paste moves the open editor. */
	Error onInstanceChanged(const ChangeEvent& change) override
	{
		if (change.parameter == kGradient || change.parameter == kLevels || change.parameter == kTracker) {
			note("host reports parameter " + std::to_string(change.parameter) + ", reason " + std::to_string(static_cast<int>(change.reason)));
			refresh();
		}
		return Error::none();
	}

	Error render(RenderContext& context) override
	{
		if (context.inputs.empty() || !context.inputs[0].connected) {
			return Error::make(ErrorCode::Unsupported, "The views probe needs a connected source");
		}
		if (context.outputIsGpu()) {
			return renderOnGpu(context);
		}
		GradientData gradient;
		HistogramLevels levels;
		static_cast<void>(GradientData::fromText(context.snapshot.string(kGradient), gradient));
		static_cast<void>(HistogramLevels::fromText(context.snapshot.string(kLevels), levels));
		const bool useGradient = context.snapshot.boolean(kUseGradient);
		const ImageView& in = context.inputs[0].view;
		const ImageView& out = context.output;
		measure(in);
		const bool sourceShown = live_.publish(0, context.inputs[0]);
		const std::size_t components = componentCount(out.desc.components);
		const Error e = context.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					std::uint8_t* to = out.pixel(x, y);
					const std::uint8_t* from = in.pixel(x, y);
					if (to == nullptr) {
						continue;
					}
					std::array<float, 4> value{0, 0, 0, 1};
					for (std::size_t c = 0; from != nullptr && c < components; ++c) {
						value[c] = readComponent(from, in.desc.depth, c);
					}
					if (components >= 3) {
						RGBA color = levels.apply(RGBA{value[0], value[1], value[2], value[3]});
						if (useGradient) {
							color = gradient.colorAt((color.r + color.g + color.b) / 3);
						}
						value = {static_cast<float>(color.r), static_cast<float>(color.g), static_cast<float>(color.b), static_cast<float>(color.a)};
					}
					for (std::size_t c = 0; c < components; ++c) {
						writeComponent(to, out.desc.depth, c, value[c]);
					}
				}
			}
		});
		const bool outputShown = !e && live_.publishOutput(1, context);
		if (sourceShown || outputShown) {
			note(std::string("published") + (sourceShown ? " source" : "") + (outputShown ? " output" : "") + " at " + std::to_string(context.args.time));
		}
		return e;
	}

private:
	Error renderOnGpu(RenderContext& context)
	{
		const bool sourceShown = live_.publish(0, context.inputs[0]);
		PixelStage stage;
		stage.operation = PixelOperation::Blend;
		stage.mix = 0.5f;
		stage.image = stageImage(&context.inputs[0]);
		stage.destination = stageOutput(context);
		const Error e = runRenderStage(context, std::move(stage));
		const bool outputShown = !e && live_.publishOutput(1, context);
		if (sourceShown || outputShown) {
			note(std::string("published") + (sourceShown ? " source" : "") + (outputShown ? " output" : "") + " from " + std::string(toString(context.outputGpu.api)) + " at " + std::to_string(context.args.time));
		}
		return e;
	}

	// ---- The views ------------------------------------------------------------------------------

	void showGradient()
	{
		if (gradientEditor_ == nullptr) {
			gradientEditor_ = std::make_shared<GradientEditor>();
			gradientEditor_->onEdit = [this](const GradientData& g) { edited(kGradient, g, false); };
			gradientEditor_->onCommit = [this](const GradientData& g) { edited(kGradient, g, true); };
		}
		refresh();
		show("gradient", makeContentView(gradientEditor_, {360, 200}), {360, 200});
	}

	void showHistogram()
	{
		if (histogramEditor_ == nullptr) {
			histogramEditor_ = std::make_shared<HistogramEditor>();
			histogramEditor_->onEdit = [this](const HistogramLevels& l) { edited(kLevels, l, false); };
			histogramEditor_->onCommit = [this](const HistogramLevels& l) { edited(kLevels, l, true); };
		}
		refresh();
		Bars bars;
		{
			const std::lock_guard<std::mutex> lock(barsMutex_);
			bars = bars_;
		}
		for (std::size_t c = 0; c < bars.size(); ++c) {
			histogramEditor_->setDistribution(static_cast<HistogramChannel>(c), std::move(bars[c]));
		}
		show("histogram", makeContentView(histogramEditor_, {360, 240}), {360, 240});
	}

	void showTracker()
	{
		if (trackerEditor_ == nullptr) {
			trackerEditor_ = std::make_shared<TrackerOptionsEditor>();
			trackerEditor_->onCommit = [this](const TrackerOptions& options) {
				ObjectTrackerData data = read<ObjectTrackerData>(kTracker);
				options.applyTo(data);
				edited(kTracker, data, true);
				note("tracker smoothing " + std::to_string(data.smoothing) + " samples " + std::to_string(data.sampleCount()));
			};
		}
		refresh();
		show("tracker", makeContentView(trackerEditor_, TrackerOptionsEditor::kPreferredSize), TrackerOptionsEditor::kPreferredSize);
	}

	void showLiveImages()
	{
		LiveImageStyle style;
		style.labels = {"Source", "Output"};
		style.showInfo = true;
		show("live images", makeContentView(std::make_shared<LiveImageView>(live_.feed(), style), {480, 180}), {480, 180});
	}

	void showVideo()
	{
		MediaSource source = MediaSource::video(address());
		source.autoplay = true;
		source.loop = true;
		showMedia(source);
	}

	void showMedia(const MediaSource& source)
	{
		note("media route " + std::to_string(static_cast<int>(mediaRouteFor(source))) + " for " + source.url);
		show("media", makeMediaView(source, {480, 320}), {480, 320});
	}

	void show(const char* name, NativeView view, const WindowSize& size)
	{
		note(std::string(name) + " view " + (view ? "made" : "missing"));
		window_->setContentView(std::move(view));
		const Error e = window_->present(size, {size.width * 3, size.height * 3});
		note(std::string("present ") + name + ": " + e.describe());
	}

	/*! Hands each editor the stored value. */
	void refresh()
	{
		if (gradientEditor_ != nullptr) {
			gradientEditor_->setGradient(read<GradientData>(kGradient));
		}
		if (histogramEditor_ != nullptr) {
			histogramEditor_->setLevels(read<HistogramLevels>(kLevels));
		}
		if (trackerEditor_ != nullptr) {
			trackerEditor_->setData(read<ObjectTrackerData>(kTracker));
		}
	}

	// ---- The values -----------------------------------------------------------------------------

	std::string text(ParameterId id)
	{
		Parameter* parameter = param(id);
		const Value value = parameter == nullptr ? Value() : parameter->current();
		return value.is<std::string>() ? value.as<std::string>() : std::string();
	}

	std::string address() { return text(kAddress); }

	template <typename Data>
	Data read(ParameterId id)
	{
		Data data;
		static_cast<void>(Data::fromText(text(id), data));
		return data;
	}

	template <typename Data>
	void edited(ParameterId id, const Data& data, bool commit)
	{
		if (Parameter* live = param(kLiveUpdate); !commit && (live == nullptr || !live->current().toBool(false))) {
			return;
		}
		// The window's events arrive outside any host action.
		const EditScope scope = edit("Edit in Window");
		const Error e = param(id)->setCurrent(Value(data.toText()));
		note("wrote parameter " + std::to_string(id) + (commit ? " (commit): " : " (drag): ") + e.describe());
	}

	/*! Counts the source's values for the histogram's bars. */
	void measure(const ImageView& image)
	{
		Bars bars;
		for (std::vector<float>& channel : bars) {
			channel.assign(kBarCount, 0.0f);
		}
		const std::size_t components = componentCount(image.desc.components);
		const RectI& b = image.desc.bounds;
		if (components < 3) {
			return;
		}
		const int step = std::max(1, b.width() / 256);
		for (int y = b.y1; y < b.y2; y += step) {
			for (int x = b.x1; x < b.x2; x += step) {
				const std::uint8_t* pixel = image.pixel(x, y);
				for (std::size_t c = 0; pixel != nullptr && c < components; ++c) {
					const float value = std::clamp(readComponent(pixel, image.desc.depth, c), 0.0f, 1.0f);
					const auto bar = static_cast<std::size_t>(value * static_cast<float>(kBarCount - 1) + 0.5f);
					bars[c + 1][bar] += 1.0f;
					if (c < 3) {
						bars[0][bar] += 1.0f;
					}
				}
			}
		}
		const std::lock_guard<std::mutex> lock(barsMutex_);
		bars_ = std::move(bars);
	}

	void note(const std::string& line) { services().log().info("views probe: " + line); }

	WindowExtension* window_{nullptr};
	std::shared_ptr<GradientEditor> gradientEditor_;
	std::shared_ptr<HistogramEditor> histogramEditor_;
	std::shared_ptr<TrackerOptionsEditor> trackerEditor_;
	LiveImagePublisher live_{std::make_shared<LiveImageFeed>(2)};
	std::mutex barsMutex_;
	Bars bars_;
};

void registerPlugins()
{
	registerKernelBackends();
	PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<ViewsProbe>>(makeManifest()));
#if defined(__APPLE__)
	PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<ViewsProbe>>(makeMetalManifest()));
#endif
}

}  // namespace

OFXGRIP_BUNDLE(registerPlugins)
