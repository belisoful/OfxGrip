// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SoftenEffect.cpp
	@brief The AEGrip sample: a blur whose strength a second layer controls.

	It is AEGrip's sample effect on OpenFX. It shows a layer request, an output larger than the layer, a
	kernel, and an arbitrary value. A circle over the layer sets the radius, and a curve in a panel over
	the image sets the falloff.
	`Soften.cpp` beside it is the kernel's C++ form, which slangc writes from `Soften.slang`.
*/
#include <ofxgrip/adapters/aegrip/EntryPoint.hpp>
#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

OFXGRIP_DECLARE_KERNEL(Soften);

using namespace ofxgrip::aegrip;

namespace {

/*! How the weight of a pixel falls from the center of the blur to its rim. */
struct Falloff {
	static constexpr std::uint16_t kVersion = 1;
	double edge{0.2};   /*!< The weight at the rim, 0 to 1. */
	double curve{1.0};  /*!< The exponent of the way there, above 0. */

	bool operator==(const Falloff&) const = default;
	void encode(ByteWriter& writer) const
	{
		writer.f64(edge);
		writer.f64(curve);
	}
	static bool decode(ByteReader& reader, std::uint16_t, Falloff& out) { return reader.f64(out.edge) && reader.f64(out.curve) && out.isValid(); }
	static Falloff interpolate(const Falloff& a, const Falloff& b, double t) { return {a.edge + (b.edge - a.edge) * t, a.curve + (b.curve - a.curve) * t}; }
	bool isValid() const noexcept { return edge >= 0 && edge <= 1 && curve > 0 && curve <= 100; }
};

/*! A circle around the layer's center, with a handle on its right that sets the radius. */
class RadiusPart final : public OverlayPart {
public:
	RadiusPart(int partId, UiParameters& params, FloatSliderParam radius) : OverlayPart(partId), params_(params), radius_(radius) {}

	bool hitTest(const Point2D& canvasPoint, const OverlayGeometry& geometry) override
	{
		const Point2D at = handle(geometry);
		return std::hypot(canvasPoint.x - at.x, canvasPoint.y - at.y) <= kReach * geometry.unitsPerPixel();
	}
	bool drag(const Point2D& canvasPoint, const Point2D&, OverlayModifiers, const OverlayGeometry& geometry) override
	{
		const Point2D middle = center(geometry);
		const double distance = std::hypot(canvasPoint.x - middle.x, canvasPoint.y - middle.y);
		return params_.set(radius_, std::min(distance, kMostRadius)).ok();
	}
	void draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry) override
	{
		const Point2D middle = center(geometry);
		const double radius = params_.value(radius_);
		kit.setColor(kit.standardColor(OverlayColorRole::Deselected));
		kit.setLineWidth(1);
		kit.ellipse({middle.x - radius, middle.y - radius}, {middle.x + radius, middle.y + radius});
		drawHandle(kit, handle(geometry), 4, selected, geometry);
	}

	static constexpr double kMostRadius = 1000;

private:
	static constexpr double kReach = 8;

	static Point2D center(const OverlayGeometry& geometry)
	{
		const RectD& layer = geometry.imageBounds;
		return {(layer.x1 + layer.x2) / 2, (layer.y1 + layer.y2) / 2};
	}
	Point2D handle(const OverlayGeometry& geometry) const
	{
		const Point2D middle = center(geometry);
		return {middle.x + params_.value(radius_), middle.y};
	}

	UiParameters& params_;
	FloatSliderParam radius_;
};

/*! The falloff as a curve from the blur's center at the left to its rim at the right. The handle at the
    rim sets the weight there. The handle in the middle bends the curve. A double click resets one. */
class FalloffControl final : public EffectControl {
public:
	FalloffControl(UiParameters& params, ArbitraryParam<Falloff> falloff) : EffectControl(params), falloff_(falloff)
	{
		addPart(std::make_unique<Handle>(kBend, *this));
		addPart(std::make_unique<Handle>(kRim, *this));
	}

private:
	static constexpr int kBend = 1;
	static constexpr int kRim = 2;
	static constexpr double kMargin = 8;
	static constexpr int kSteps = 48;

	class Handle final : public OverlayPart {
	public:
		Handle(int partId, FalloffControl& owner) : OverlayPart(partId), owner_(owner) {}
		bool hitTest(const Point2D& canvasPoint, const OverlayGeometry& geometry) override
		{
			const Point2D at = place(geometry);
			return std::hypot(canvasPoint.x - at.x, canvasPoint.y - at.y) <= kMargin;
		}
		bool drag(const Point2D& canvasPoint, const Point2D&, OverlayModifiers, const OverlayGeometry& geometry) override
		{
			const RectD plot = plotOf(geometry);
			const double weight = std::clamp((canvasPoint.y - plot.y1) / (plot.y2 - plot.y1), 0.0, 1.0);
			Falloff falloff = owner_.falloff();
			if (partId() == kRim) {
				falloff.edge = weight;
			} else if (falloff.edge < 1) {
				// The curve passes the handle halfway to the rim. A flat curve has nothing to bend.
				const double fall = std::clamp((1 - weight) / (1 - falloff.edge), 0.001, 0.999);
				falloff.curve = -std::log2(fall);
			}
			return owner_.store(falloff);
		}
		bool doubleClick(const Point2D&, OverlayModifiers, const OverlayGeometry&) override
		{
			Falloff falloff = owner_.falloff();
			(partId() == kRim ? falloff.edge : falloff.curve) = partId() == kRim ? Falloff{}.edge : Falloff{}.curve;
			return owner_.store(falloff);
		}
		void draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry) override { drawHandle(kit, place(geometry), 4, selected, geometry); }

	private:
		Point2D place(const OverlayGeometry& geometry) const { return owner_.onCurve(partId() == kRim ? 1.0 : 0.5, geometry); }
		FalloffControl& owner_;
	};

	static RectD plotOf(const OverlayGeometry& geometry)
	{
		const RectD& row = geometry.imageBounds;
		return {row.x1 + kMargin, row.y1 + kMargin, row.x2 - kMargin, row.y2 - kMargin};
	}
	Falloff falloff() { return params().value(falloff_); }
	/*! Writes a changed value. A drag that changes nothing leaves no step to undo. */
	bool store(const Falloff& value) { return !(value == falloff()) && params().set(falloff_, value).ok(); }
	Point2D onCurve(double distance, const OverlayGeometry& geometry)
	{
		const Falloff value = falloff();
		const RectD plot = plotOf(geometry);
		const double weight = 1 + (value.edge - 1) * std::pow(distance, value.curve);
		return {plot.x1 + distance * (plot.x2 - plot.x1), plot.y1 + weight * (plot.y2 - plot.y1)};
	}
	void drawBackground(DrawKit& kit, const OverlayGeometry& geometry) override
	{
		const RectD plot = plotOf(geometry);
		kit.setColor(kit.standardColor(OverlayColorRole::Background));
		kit.rectangle({geometry.imageBounds.x1, geometry.imageBounds.y1}, {geometry.imageBounds.x2, geometry.imageBounds.y2});
		kit.setLineWidth(1);
		kit.setColor(OverlayPart::fillColor(false));
		kit.lineLoop({{plot.x1, plot.y1}, {plot.x2, plot.y1}, {plot.x2, plot.y2}, {plot.x1, plot.y2}});
		std::vector<Point2D> curve;
		for (int i = 0; i <= kSteps; ++i) {
			curve.push_back(onCurve(static_cast<double>(i) / kSteps, geometry));
		}
		kit.setColor(kit.standardColor(OverlayColorRole::Deselected));
		kit.lineStrip(curve);
	}

	ArbitraryParam<Falloff> falloff_;
};

class SoftenEffect final : public Effect {
	static constexpr LayerRequest kSource{1};
	static constexpr LayerRequest kMatte{2};

	void setup(EffectDescriptor& effect) override
	{
		effect.name = "Soften";
		effect.matchName = "BELI AEGrip Soften";
		effect.category = "OfxGrip";
		effect.version = {1, 0, 0};
		effect.about = "Blurs a layer. The alpha of a matte layer sets how much.";
		effect.expandsOutput = true;
		effect.rendersOnGpu = true;
		effect.drawsOverlay = true;
	}

	void declareParams(ParamDeclarations& params) override
	{
		radius_ = params.floatSlider(1, "Radius").range(0, RadiusPart::kMostRadius).slider(0, 100).defaultValue(10).precision(1);
		matte_ = params.layer(2, "Matte");
		falloff_ = params.arbitrary<Falloff>(3, "Falloff").control(200, 80);
	}

	std::unique_ptr<EffectControl> createOverlay(UiParameters& params) const override
	{
		auto overlay = std::make_unique<EffectControl>(params);
		overlay->addPart(std::make_unique<RadiusPart>(1, params, radius_));
		return overlay;
	}

	std::unique_ptr<EffectControl> createControl(ParameterId, UiParameters& params) const override
	{
		return std::make_unique<FalloffControl>(params, falloff_);
	}

	Error preRender(PreRender& pre) const override
	{
		// A length in pixels is stated at full resolution.
		const Point2D scale = pre.info().downsample;
		const double reach = pre.value(radius_) * std::max(scale.x, scale.y);
		pre.request(kSource, pre.requested().grownBy(reach));
		pre.request(kMatte, matte_, pre.requested());
		pre.resultFrom(kSource, reach);
		return Error::none();
	}

	Error render(const RenderFrame& frame) const override
	{
		const Falloff& falloff = frame.value(falloff_);
		return kernel_.run(frame,
		                   {{"radius", frame.value(radius_)},
		                    {"edge", falloff.edge},
		                    {"curve", falloff.curve},
		                    {"hasMatte", frame.snapshot().layer(kMatte)->extent.connected}},
		                   {kSource, kMatte});
	}

	FloatSliderParam radius_;
	LayerParam matte_;
	ArbitraryParam<Falloff> falloff_;
	FrameKernel kernel_{OFXGRIP_KERNEL(Soften)};
};

}  // namespace

OFXGRIP_AEGRIP_EFFECT(SoftenEffect, "com.belisoful.ofxgrip.soften")
