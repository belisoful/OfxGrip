// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The editors in a parameter's panel, without a host and through the mini host.
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/RowContent.hpp>
#include <ofxgrip/adapters/aegrip/ValueControls.hpp>

#include "ofxKeySyms.h"

using namespace sample;

using ofxgrip::CurveSet;
using ofxgrip::CurveSetEditor;
using ofxgrip::GradientData;
using ofxgrip::GradientEditor;
using ofxgrip::HistogramChannel;
using ofxgrip::HistogramEditor;
using ofxgrip::HistogramLevel;
using ofxgrip::HistogramLevels;
using ofxgrip::ObjectTrackerData;
using ofxgrip::OverlayModifier;
using ofxgrip::RecordingDrawKit;

namespace {

/*! An effect with one parameter for each editor. */
class Rows final : public Effect {
public:
	GradientParam ramp;
	CurvesParam curves;
	HistogramParam levels;
	TrackerParam tracker;
	const std::vector<CurveChannel> channels{{"luma", "Luma"}, {"red", "Red"}};

	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Rows";
		descriptor.matchName = "com.example.rows";
		descriptor.category = "Samples";
	}
	void declareParams(ParamDeclarations& params) override
	{
		const auto size = [](auto builder, WindowSize row) { return builder.control(static_cast<int>(row.width), static_cast<int>(row.height)); };
		ramp = size(params.arbitrary<GradientValue>(1, "Ramp"), kGradientRow);
		curves = size(params.arbitrary<CurvesValue>(2, "Curves"), curvesRow(2));
		levels = size(params.arbitrary<HistogramValue>(3, "Levels"), kHistogramRow);
		tracker = size(params.arbitrary<TrackerValue>(4, "Tracker"), kTrackerRow);
	}
	std::unique_ptr<EffectControl> createControl(ParameterId id, UiParameters& params) const override
	{
		switch (id) {
		case 1:
			return makeGradientControl(params, access(params, ramp));
		case 2:
			return makeCurvesControl(params, channels, access(params, curves));
		case 3:
			return makeHistogramControl(params, access(params, levels));
		default:
			return makeTrackerControl(params, access(params, tracker));
		}
	}
	/*! Red once the gradient was edited. */
	Error render(const RenderFrame& frame) const override
	{
		const float level = frame.value(ramp) == GradientValue() ? 0.0f : 1.0f;
		return frame.forEachPixel([level](int, int) { return PixelF{level, 0, 0, 1}; });
	}
};

class Held final : public ControlHost {
public:
	explicit Held(TableHost& host) : host_(host) {}
	ParamHost& params() override { return host_; }
	const Instance& instance() override { return instance_; }
	Instance& editInstance() override { return instance_; }

private:
	TableHost& host_;
	Instance instance_{Instance::create(nullptr)};
};

class RowControl : public ::testing::Test {
protected:
	void SetUp() override
	{
		std::vector<Error> problems;
		declaration = EffectDeclaration::make([] { return std::make_unique<Rows>(); }, problems);
		ASSERT_TRUE(declaration != nullptr);
		rows = static_cast<const Rows*>(&declaration->effect());
		params = std::make_unique<UiParameters>(declaration->params(), held, ControlPanel::EffectControls);
	}
	void open(ParameterId id, WindowSize size)
	{
		geometry.imageBounds = {0, 0, size.width, size.height};
		control = rows->createControl(id, *params);
		control->clock = [this] { return seconds; };
	}
	bool press(Point2D at, OverlayModifiers modifiers = {})
	{
		seconds += 1;
		const UiParameters::UserEvent event(*params);
		return control->penDown(at, modifiers, geometry);
	}
	bool drag(Point2D at)
	{
		const UiParameters::UserEvent event(*params);
		return control->penMotion(at, {}, geometry);
	}
	bool release(Point2D at)
	{
		const UiParameters::UserEvent event(*params);
		return control->penUp(at, {}, geometry);
	}
	template <typename Handle>
	auto value(Handle handle)
	{
		return ParamReader(declaration->params(), host).value(handle);
	}

	std::shared_ptr<const EffectDeclaration> declaration;
	const Rows* rows{nullptr};
	TableHost host;
	Held held{host};
	std::unique_ptr<UiParameters> params;
	std::unique_ptr<EffectControl> control;
	OverlayGeometry geometry;
	double seconds{0};
};

}  // namespace

TEST_F(RowControl, AMidpointsDragWritesTheGradientAtEveryStep)
{
	open(1, kGradientRow);
	GradientEditor twin;
	twin.setSize(kGradientRow);
	const Point2D middle = twin.midpointPosition(0);
	press(middle);
	EXPECT_TRUE(control->dragging());
	EXPECT_TRUE(drag({middle.x + 20, middle.y}));
	const GradientData during = value(rows->ramp).data;
	EXPECT_NE(during, GradientValue().data);
	drag({middle.x + 40, middle.y});
	EXPECT_NE(value(rows->ramp).data, during);
	release({middle.x + 40, middle.y});
	EXPECT_FALSE(control->dragging());
	EXPECT_NE(value(rows->ramp).data, during);
}

TEST_F(RowControl, APanelShowsAValueThatChangedElsewhere)
{
	open(3, kHistogramRow);
	HistogramLevels levels;
	levels.channel(HistogramChannel::RGB).whiteIn = 0.5;
	ParamWriter(declaration->params(), host).set(rows->levels, levels);
	HistogramEditor twin;
	twin.setSize(kHistogramRow);
	twin.setLevels(levels);
	const Point2D white = twin.markerPosition(HistogramLevel::WhiteIn);
	press(white);
	drag({white.x + 20, white.y});
	release({white.x + 20, white.y});
	EXPECT_NEAR(value(rows->levels).data.channel(HistogramChannel::RGB).whiteIn, 0.5 + 20 / twin.graphBounds().width(), 1e-6);
}

TEST_F(RowControl, EachCurveHasAStripThatEditsIt)
{
	open(2, curvesRow(2));
	CurveSetEditor twin(rows->channels);
	twin.setSize(curvesRow(2));
	const RectD strip = twin.stripBounds(1);
	const Point2D place{(strip.x1 + strip.x2) / 2, strip.y1 + strip.height() * 0.8};
	press(place);
	release(place);
	const CurveSet set = value(rows->curves).data;
	EXPECT_EQ(set.keys(), std::vector<std::string>{"red"});
	EXPECT_EQ(set.curve("red")->points().size(), 3u);
}

TEST_F(RowControl, TheTrackersOptionsAreWritten)
{
	open(4, kTrackerRow);
	RecordingDrawKit kit;
	control->draw(kit, geometry);
	EXPECT_FALSE(kit.records.empty());
	// A press on every place of the panel changes some option.
	const ObjectTrackerData before = value(rows->tracker).data;
	for (double y = 2; y < kTrackerRow.height && value(rows->tracker).data == before; y += 6) {
		for (double x = 2; x < kTrackerRow.width; x += 8) {
			press({x, y});
			release({x, y});
		}
	}
	EXPECT_NE(value(rows->tracker).data, before);
}

TEST_F(RowControl, AControlClickOpensTheEditorsMenuInThePanel)
{
	open(1, kGradientRow);
	control->macConvention = true;
	auto& shown = static_cast<ContentControl&>(*control);
	GradientEditor twin;
	twin.setSize(kGradientRow);
	twin.setGradient(GradientValue().data);
	const Point2D stop = twin.stopPosition(0);
	const std::vector<ViewMenuItem> items = twin.menu(stop);
	const auto reverse = static_cast<std::size_t>(std::find_if(items.begin(), items.end(), [](const ViewMenuItem& item) { return item.title == "Reverse Gradient"; }) - items.begin());
	ASSERT_LT(reverse, items.size());
	OverlayModifiers modifiers;
	modifiers.set(OverlayModifier::Control);
	const auto center = [](const RectD& row) { return Point2D{(row.x1 + row.x2) / 2, (row.y1 + row.y2) / 2}; };

	EXPECT_TRUE(press(stop, modifiers));
	EXPECT_FALSE(control->dragging());
	for (std::size_t i = 0; i < items.size(); ++i) {
		const std::optional<RectD> row = shown.menuRow(i);
		ASSERT_TRUE(row.has_value());
		EXPECT_GE(row->x1, 0);
		EXPECT_GE(row->y1, -1e-9);
		EXPECT_LE(row->x2, kGradientRow.width);
		EXPECT_LE(row->y2, kGradientRow.height + 1e-9);
	}
	const Point2D chosen = center(*shown.menuRow(reverse));
	EXPECT_TRUE(drag(chosen)) << "the row under the pointer stands out";
	EXPECT_FALSE(drag(chosen));
	RecordingDrawKit kit;
	control->draw(kit, geometry);
	EXPECT_GE(kit.count("text"), static_cast<std::size_t>(std::count_if(items.begin(), items.end(), [](const ViewMenuItem& item) { return !item.title.empty(); })));
	EXPECT_TRUE(control->keyDown(kOfxKey_Escape, {}, geometry));
	EXPECT_FALSE(shown.menuRow(0).has_value());
	EXPECT_EQ(value(rows->ramp).data, GradientValue().data) << "the user chose nothing";

	press(stop, modifiers);
	press(chosen);
	EXPECT_FALSE(shown.menuRow(0).has_value());
	EXPECT_NE(value(rows->ramp).data, GradientValue().data);
}

TEST(RowControlInTheHost, AnEditIsOneChangeThatTheRenderAndTheProjectSee)
{
	EffectRig rig([] { return std::make_unique<Rows>(); });
	expectPixel(rig.instance->render({}), 3, 3, {0, 0, 0, 1});
	GradientEditor twin;
	twin.setSize(kGradientRow);
	const Point2D middle = twin.midpointPosition(0);
	// The panel lies eight pixels inside the layer's lower left corner.
	const Point2D at{middle.x + 8, middle.y + 8};
	const auto dragRight = [&] {
		rig.instance->overlayPenDown(at);
		rig.instance->overlayPenMotion({at.x + 30, at.y});
		rig.instance->overlayPenUp({at.x + 30, at.y});
	};
	ASSERT_EQ(rig.instance->overlayDraw(), kOfxStatOK);
	dragRight();
	expectPixel(rig.instance->render({}), 3, 3, {0, 0, 0, 1});
	std::string open;
	for (const std::string& name : rig.instance->paramNames()) {
		if (name.starts_with("p1") && name != "p1") {
			open = name;
		}
	}
	ASSERT_FALSE(open.empty()) << "the switch of the panel";
	rig.instance->setParam(open, {1});
	ASSERT_EQ(rig.instance->overlayDraw(), kOfxStatOK);
	EXPECT_FALSE(rig.instance->drawCalls().empty());
	dragRight();
	expectPixel(rig.instance->render({}), 3, 3, {1, 0, 0, 1});
	rig.reopen();
	expectPixel(rig.instance->render({}), 3, 3, {1, 0, 0, 1});
}

TEST(RowContent, ALongTextEndsWithAnEllipsisBetweenCharacters)
{
	RecordingDrawKit kit;
	const double wide = kit.textSize("ab\xC3\xA9").x;
	EXPECT_EQ(fittingText(kit, "ab\xC3\xA9", wide), "ab\xC3\xA9");
	EXPECT_EQ(fittingText(kit, "one\ntwo", 1000), "one\xE2\x80\xA6");
	const std::string cut = fittingText(kit, "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", kit.textSize("abcdefg").x);
	EXPECT_LE(kit.textSize(cut).x, kit.textSize("abcdefg").x);
	EXPECT_EQ(cut.size() % 2, 1u) << "whole characters of two bytes, then an ellipsis of three";
	EXPECT_EQ(fittingText(kit, "abc", 0), "\xE2\x80\xA6");
}

TEST(RowContent, ACaptionAndADividerDrawWhatTheyAre)
{
	RecordingDrawKit kit;
	CaptionRow banner(CaptionStyle::Banner);
	banner.setSize({200, 20});
	banner.setText("Title");
	banner.draw(kit);
	EXPECT_EQ(kit.count("rect"), 1u);
	EXPECT_EQ(kit.count("text"), 1u);
	kit.records.clear();
	CaptionRow empty;
	empty.setSize({200, 20});
	empty.draw(kit);
	EXPECT_EQ(kit.count("text") + kit.count("rect"), 0u);
	DividerRow divider{DividerLayout{}};
	divider.setSize({200, 12});
	divider.draw(kit);
	EXPECT_EQ(kit.count("rect"), 1u);
}
