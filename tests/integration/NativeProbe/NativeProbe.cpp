// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// A native OpenFX effect in a bundle of its own. The integration tests load it in the mini host,
// and a person loads it in a real host: it brightens a disc around a handle, and its log states
// what the host reports.
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/effect/Registration.hpp>
#include <ofxgrip/ofx/ext/Resolve.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <set>
#include <sstream>
#include <string>

using namespace ofxgrip;

namespace {

const char* pageName(resolve::Page page)
{
	switch (page) {
	case resolve::Page::Edit: return "Edit";
	case resolve::Page::Color: return "Color";
	case resolve::Page::Fusion: return "Fusion";
	case resolve::Page::None: break;
	}
	return "none";
}

/*! Multiplies the output, after the effect's own render. */
class Master final : public Component {
public:
	void describe(ContextDescriptor& context) override
	{
		master_ = context.params().addDouble("master").label("Master").defaultValue(1).range(0, 4).displayRange(0, 2);
	}
	Error rendered(ImageEffect&, RenderFrame& frame) override
	{
		const auto gain = static_cast<float>(master_.in(frame.snapshot, 1));
		const ImageView& out = frame.output;
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					if (std::uint8_t* pixel = out.pixel(x, y)) {
						for (std::size_t c = 0; c < std::min<std::size_t>(componentCount(out.desc.components), 3); ++c) {
							writeComponent(pixel, out.desc.depth, c, readComponent(pixel, out.desc.depth, c) * gain);
						}
					}
				}
			}
		});
	}

private:
	DoubleParam master_;
};

class NativeProbe final : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) override
	{
		effect.label = "Native Probe";
		effect.grouping = "OfxGrip Tests";
		effect.description = "Brightens a disc around a handle.";
		effect.contexts = {EffectKind::Filter, EffectKind::General};
		effect.overlay = true;
	}

	void describeInContext(ContextDescriptor& context) override
	{
		if (context.context() == EffectKind::General) {
			context.addClip(kClipSource);
		}
		ParamSetDescriptor& params = context.params();
		gain_ = params.addDouble("gain").label("Gain").hint("The factor inside the disc").defaultValue(2).range(0, 8).displayRange(0, 4);
		center_ = params.addDouble2D("center").label("Center").doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5});
		const GroupParam group = params.addGroup("shape").label("Shape");
		radius_ = params.addDouble("radius").label("Radius").hint("A fraction of the project height").defaultValue(0.25).range(0, 2).displayRange(0, 1).parent(group);
		tint_ = params.addRGB("tint").label("Tint").defaultValue({1, 1, 1}).parent(group);
		invert_ = params.addBoolean("invert").label("Outside").defaultValue(false).parent(group);
		reset_ = params.addPushButton("reset").label("Reset");
		stamp_ = params.addInteger("stamp").label("Stamp").hint("The first creation writes 42").defaultValue(0).range(0, 100);
		context.add<Master>();
	}

	Error created() override
	{
		std::ostringstream line;
		line << "created page=" << pageName(resolve::page(*this)) << " source=" << (resolve::sourceFilePath(*this) ? "stated" : "none") << " project=" << host().time().projectSize().x << "x" << host().time().projectSize().y << " center=" << params().get(center_).x << "," << params().get(center_).y << " stamp=" << params().get(stamp_);
		host().log().info(line.str());
		// A reopened project that states 0 lost a number written during creation (Q-RESOLVE-042).
		return params().get(stamp_) == 0 ? params().set(stamp_, 42) : Error::none();
	}

	Error changed(const InstanceChangedArgs& change) override
	{
		host().log().info("changed " + change.name);
		if (change.name != reset_.name) {
			return Error::none();
		}
		const ParamSet::Edit edit(params(), "Reset the disc");
		const Point2D size = host().time().projectSize();
		const Point2D offset = host().time().projectOffset();
		if (Error e = params().set(center_, {offset.x + size.x / 2, offset.y + size.y / 2})) {
			return e;
		}
		return params().set(gain_, 2);
	}

	std::optional<Identical> identity(const IsIdentityArgs&, const RenderSnapshot& snapshot) override
	{
		const RGB tint = tint_.in(snapshot, {1, 1, 1});
		const bool plain = tint == RGB{1, 1, 1} && std::abs(gain_.in(snapshot) - 1) < 1e-9;
		const Value* master = snapshot.value(params().declaration("master")->id);
		return plain && master != nullptr && std::abs(master->toDouble() - 1) < 1e-9 ? std::optional<Identical>(Identical{}) : std::nullopt;
	}

	Error render(RenderFrame& frame) override
	{
		const RenderSnapshot& s = frame.snapshot;
		const RenderInfo& info = s.info();
		if (frame.args.time <= 0) {
			std::ostringstream line;
			line << "render time=" << frame.args.time << " scale=" << info.renderScale.x << " project=" << info.projectSize.x << "x" << info.projectSize.y << " sourceFrame=" << resolve::sourceFrame(frame.args).value_or(-1);
			host().log().info(line.str());
		}
		const InputImage* source = frame.source();
		const ImageView& out = frame.output;
		const Point2D center = center_.in(s);
		logPlace(info, center);
		const double radius = radius_.in(s) * info.projectSize.y;
		const double gain = gain_.in(s, 1);
		const RGB tint = tint_.in(s, {1, 1, 1});
		const std::array<double, 4> inside{gain * tint.r, gain * tint.g, gain * tint.b, 1};
		const bool invert = invert_.in(s);
		const std::size_t components = componentCount(out.desc.components);
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					std::uint8_t* pixel = out.pixel(x, y);
					if (pixel == nullptr) {
						continue;
					}
					const std::uint8_t* in = source != nullptr && source->connected ? source->view.pixel(x, y) : nullptr;
					const double dx = (x + 0.5) * info.pixelAspect / info.renderScale.x - center.x;
					const double dy = (y + 0.5) / info.renderScale.y - center.y;
					const bool lit = (dx * dx + dy * dy <= radius * radius) != invert;
					for (std::size_t c = 0; c < components; ++c) {
						const double factor = lit && components >= 3 ? inside[c] : 1;
						writeComponent(pixel, out.desc.depth, c, in != nullptr ? static_cast<float>(readComponent(in, source->view.desc.depth, c) * factor) : 0.0f);
					}
				}
			}
		});
	}

	std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) override
	{
		auto control = std::make_unique<OverlayControl>(parameters);
		control->addPart(std::make_unique<PointHandlePart>(1, center_.id));
		return control;
	}

private:
	/*! Logs each new combination of size and center once, on every page. */
	void logPlace(const RenderInfo& info, Point2D center)
	{
		std::ostringstream line;
		line << "drawn scale=" << info.renderScale.x << " project=" << info.projectSize.x << "x" << info.projectSize.y << " center=" << center.x << "," << center.y;
		const std::lock_guard<std::mutex> lock(placesMutex_);
		if (places_.insert(line.str()).second) {
			host().log().info(line.str());
		}
	}

	std::mutex placesMutex_;
	std::set<std::string> places_;
	DoubleParam gain_;
	Double2DParam center_;
	DoubleParam radius_;
	RGBParam tint_;
	BooleanParam invert_;
	ButtonParam reset_;
	IntegerParam stamp_;
};

void registerEffects()
{
	EffectRegistration registration;
	registration.identifier = "com.belisoful.ofxgrip.test.nativeprobe";
	registration.major = 2;
	registration.minor = 3;
	registration.deprecatedMajors = {1};
	registerEffect<NativeProbe>(std::move(registration));
}

}  // namespace

OFXGRIP_BUNDLE(registerEffects)
