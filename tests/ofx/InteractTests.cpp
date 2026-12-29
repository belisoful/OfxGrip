// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The overlay interact through the adapter and the mini host: the descriptor's interact entry,
// the draw-suite and OpenGL paths, pen events that drag parameters inside one edit, modifier
// tracking from key events, hover redraws, and the quirks the adapter applies.
#include <ofxgrip/core/OverlayPath.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/GlFunctions.hpp>
#include <ofxgrip/ofx/Interact.hpp>
#include <ofxgrip/ofx/PointerButtons.hpp>
#include <ofxgrip/ofx/Plugin.hpp>

#include "ofxDrawSuite.h"
#include "ofxImageEffect.h"
#include "ofxInteract.h"
#include "ofxKeySyms.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

enum : ParameterId { kCenter = 100, kRadius = 101, kAngle = 102, kCount = 103 };

EffectManifest overlayManifest(bool overlay)
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.overlaytest";
	m.identity.uuid = "33333333-3333-4333-8333-333333333333";
	m.identity.name = "Overlay Test";
	m.identity.grouping = "OfxGrip Tests";
	m.version = Version{1, 0, 0};
	if (overlay) {
		m.properties["overlay"] = Value(true);
	}
	m.parameters.push_back(ParameterSpec::pointParam(kCenter, "center", "Center", {50, 50}));
	m.parameters.push_back(ParameterSpec::floatParam(kRadius, "radius", "Radius", 20, 0, 1000));
	m.parameters.push_back(ParameterSpec::angleParam(kAngle, "angle", "Angle", 0));
	m.parameters.push_back(ParameterSpec::intParam(kCount, "count", "Count", 3, 0, 10));
	return m;
}

struct Seen {
	int creates{0};
	int keys{0};
	int changes{0};
};

Seen& seen()
{
	static Seen s;
	return s;
}

class KeyPart final : public OverlayPart {
public:
	KeyPart() : OverlayPart(9) {}
	bool keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		++seen().keys;
		if (keySymbol == kOfxKey_plus) {
			double count = 0;
			control()->parameters().getNumber(kCount, geometry.time, count);
			return control()->parameters().setNumber(kCount, geometry.time, count + (modifiers.has(OverlayModifier::Shift) ? 10 : 1));
		}
		return false;
	}
};

class OverlayEffect final : public Effect {
public:
	std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) override
	{
		++seen().creates;
		auto control = std::make_unique<OverlayControl>(parameters);
		control->addParts(circleParts(kOverlayShapeAll, 1, kCenter, kRadius, kAngle));
		control->addPart(std::make_unique<KeyPart>());
		auto hud = std::make_unique<HudPart>(10, "hud");
		control->addPart(std::move(hud));
		return control;
	}
	Error onInstanceChanged(const ChangeEvent&) override
	{
		++seen().changes;
		return Error::none();
	}
	Error render(RenderContext&) override { return Error::none(); }
};

class Interact : public ::testing::Test {
protected:
	void SetUp() override
	{
		seen() = Seen{};
		PluginRegistry::instance().clear();
	}
	void TearDown() override
	{
		instance_.reset();
		host_.reset();
		PluginRegistry::instance().clear();
	}
	void start(HostOptions options = HostOptions::spec(), bool overlay = true)
	{
		index_ = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<OverlayEffect>>(overlayManifest(overlay)));
		ASSERT_GE(index_, 0);
		host_ = std::make_unique<MiniHost>(options);
		ASSERT_EQ(host_->load(PluginRegistry::instance().plugin(index_), "/tmp/overlay.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		Project project;
		project.width = 200;
		project.height = 100;
		instance_ = host_->createInstance(kOfxImageEffectContextFilter, project);
		ASSERT_NE(instance_, nullptr);
	}
	static std::size_t count(const std::vector<DrawCall>& calls, const char* op)
	{
		std::size_t n = 0;
		for (const DrawCall& call : calls) {
			n += call.op == op ? 1u : 0u;
		}
		return n;
	}
	int index_{-1};
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

TEST_F(Interact, DeclaresTheDrawSuiteInteractAndDrawsThroughIt)
{
	start();
	EXPECT_EQ(instance_->overlayVersion(), 2);
	ASSERT_TRUE(instance_->hasOverlay());
	EXPECT_EQ(seen().creates, 1);
	EXPECT_NE(host_->descriptorProps()->getPointer(kOfxImageEffectPluginPropOverlayInteractV2), nullptr);
	EXPECT_EQ(host_->descriptorProps()->getPointer(kOfxImageEffectPluginPropOverlayInteractV1), nullptr);
	ASSERT_EQ(instance_->overlayDraw(0, {2.0, 2.0}), kOfxStatOK);
	const std::vector<DrawCall>& calls = instance_->drawCalls();
	EXPECT_EQ(count(calls, "polygon"), 1u);           // the circle body
	EXPECT_EQ(count(calls, "loop"), 1u + 1u + 1u);    // the rim, the radius handle, the rotation handle
	EXPECT_EQ(count(calls, "lines"), 1u);             // the rotation spoke
	EXPECT_EQ(count(calls, "text"), 1u);              // the HUD
	EXPECT_GT(count(calls, "colour"), 0u);
	EXPECT_GT(count(calls, "width"), 0u);
	// Handles scale with the pixel scale: 4 px × 2 units.
	bool sawHandle = false;
	for (const DrawCall& call : calls) {
		if (call.op == "loop" && call.points.size() == 4 && call.points[0].x == 70 - 8 && call.points[0].y == 50 - 8) {
			sawHandle = true;
		}
	}
	EXPECT_TRUE(sawHandle);
	const std::vector<std::string> log = host_->actionLog();
	EXPECT_NE(std::find(log.begin(), log.end(), "interact:describe"), log.end());
	EXPECT_NE(std::find(log.begin(), log.end(), "interact:createInstance"), log.end());
}

TEST_F(Interact, PenEventsDragParametersInsideOneEdit)
{
	start();
	// Away from every part: not handled, nothing changes.
	EXPECT_EQ(instance_->overlayPenDown({150, 90}), kOfxStatReplyDefault);
	EXPECT_EQ(instance_->overlayPenUp({150, 90}), kOfxStatReplyDefault);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{50, 50}));
	// The body: a drag moves the center; the edit brackets the drag.
	EXPECT_EQ(instance_->overlayPenDown({55, 55}), kOfxStatOK);
	EXPECT_EQ(instance_->editDepth(), 1);
	EXPECT_EQ(instance_->overlayPenMotion({58, 57}), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{53, 52}));
	EXPECT_EQ(instance_->overlayPenUp({60, 60}), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{55, 55}));
	EXPECT_EQ(instance_->editDepth(), 0);
	ASSERT_FALSE(instance_->editNames().empty());
	EXPECT_EQ(instance_->editNames().back(), "Overlay");
	// The radius handle at the rim's angle 0 writes the distance.
	EXPECT_EQ(instance_->overlayPenDown({75, 55}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenMotion({85, 55}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenUp({85, 55}), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "radius"), std::vector<double>{30});
	// Shift arrives as a key: the rotation handle snaps to 45°. Its tip rides a spoke 24 px past
	// the rim: radius 30 + 24 at angle 0.
	EXPECT_EQ(instance_->overlayKeyDown(kOfxKey_Shift_L), kOfxStatReplyDefault);
	EXPECT_EQ(instance_->overlayPenDown({55 + 54, 55}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenMotion({55 + 20, 55 + 21}), kOfxStatOK);
	EXPECT_NEAR(numericValue(*instance_, "angle")[0], 3.14159265358979323846 / 4.0, 1e-9);
	EXPECT_EQ(instance_->overlayPenUp({55 + 20, 55 + 21}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayKeyUp(kOfxKey_Shift_L), kOfxStatReplyDefault);
	EXPECT_EQ(instance_->overlayPenDown({55 + 54 * std::cos(0.7853981634), 55 + 54 * std::sin(0.7853981634)}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenMotion({55 + 20, 55 + 21}), kOfxStatOK);
	EXPECT_NEAR(numericValue(*instance_, "angle")[0], std::atan2(21.0, 20.0), 1e-9);
	EXPECT_EQ(instance_->overlayPenUp({55 + 20, 55 + 21}), kOfxStatOK);
	// A hover change asks for a redraw; a pen motion without a drag is not consumed.
	const int before = instance_->overlayRedrawRequests();
	EXPECT_EQ(instance_->overlayPenMotion({56, 56}), kOfxStatReplyDefault);
	EXPECT_EQ(instance_->overlayRedrawRequests(), before + 1);
	EXPECT_EQ(instance_->overlayPenMotion({56, 57}), kOfxStatReplyDefault);
	EXPECT_EQ(instance_->overlayRedrawRequests(), before + 1);
	// Keys reach the parts; Shift is read from the tracked modifiers.
	EXPECT_EQ(instance_->overlayKeyDown(kOfxKey_plus, "+"), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "count"), std::vector<double>{4});
	EXPECT_EQ(instance_->overlayKeyDown(kOfxKey_Shift_R), kOfxStatReplyDefault);
	EXPECT_EQ(instance_->overlayKeyDown(kOfxKey_plus, "+"), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "count"), std::vector<double>{14});
	EXPECT_EQ(instance_->overlayKeyDown(kOfxKey_a, "a"), kOfxStatReplyDefault);
	EXPECT_EQ(seen().keys, 3);
	EXPECT_EQ(instance_->overlayGainFocus(), kOfxStatOK);
	// Losing focus mid-drag ends the drag where it is and clears the modifiers.
	EXPECT_EQ(instance_->overlayPenDown({55, 55}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenMotion({57, 58}), kOfxStatOK);
	const std::vector<double> dragged = numericValue(*instance_, "center");
	EXPECT_EQ(instance_->overlayLoseFocus(), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "center"), dragged);
	EXPECT_EQ(instance_->editDepth(), 0);
	EXPECT_EQ(instance_->overlayKeyDown(kOfxKey_plus, "+"), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "count"), std::vector<double>{15});
}

TEST_F(Interact, ADragWritesAKeyframeOnlyOnAnAnimatedParameter)
{
	start();
	Param* center = instance_->param("center");
	Param* radius = instance_->param("radius");
	ASSERT_NE(center, nullptr);
	ASSERT_NE(radius, nullptr);
	// No keys: the drag changes the value and adds none.
	EXPECT_EQ(instance_->overlayPenDown({55, 55}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenMotion({60, 58}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenUp({60, 58}), kOfxStatOK);
	EXPECT_EQ(center->keyCount(), 0);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{55, 53}));
	// One key: the drag writes a key at the overlay's time.
	radius->setNumericValueAt(10, {20});
	ASSERT_EQ(radius->keyCount(), 1);
	EXPECT_EQ(instance_->overlayPenDown({75, 53}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenMotion({85, 53}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenUp({85, 53}), kOfxStatOK);
	EXPECT_EQ(radius->keyCount(), 2);
	EXPECT_EQ(radius->numericValueAt(0), std::vector<double>{30});
	EXPECT_EQ(radius->numericValueAt(10), std::vector<double>{20});
}

TEST_F(Interact, AShrunkResolveProjectKeepsTheControlInFullSizeUnits)
{
	// Q-RESOLVE-041: a reduced playback resolution halves the project and keeps the scale at 1.
	start(HostOptions::resolve21());
	ASSERT_EQ(instance_->overlayDraw(0, {1.0, 1.0}), kOfxStatOK);
	instance_->props().setDoubles(kOfxImageEffectPropProjectSize, {100, 50});
	instance_->props().setDoubles(kOfxImageEffectPropProjectExtent, {100, 50});
	ASSERT_EQ(instance_->overlayDraw(0, {1.0, 1.0}), kOfxStatOK);
	// The radius handle sits at the effect's (70, 50) with a half side of 4 px; the host draws
	// it at half the coordinates. Resolve's pixel scale is in full-size units, so 4 px are 2
	// host units (Windows probe, 2026-12-06).
	bool sawHandle = false;
	for (const DrawCall& call : instance_->drawCalls()) {
		if (call.op == "loop" && call.points.size() == 4 && call.points[0].x == 35 - 2 && call.points[0].y == 25 - 2) {
			sawHandle = true;
		}
	}
	EXPECT_TRUE(sawHandle);
	// A drag in host units moves the center in the effect's units. The rim's hit band covers
	// a 10 px circle, so the drag widens it first.
	instance_->param("radius")->setNumericValue({40});
	EXPECT_EQ(instance_->overlayPenDown({25.5, 25.5}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenMotion({27, 26.5}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenUp({27, 26.5}), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{53, 52}));
}

namespace {

bool secondaryButtonHeld() noexcept
{
	return true;
}

}  // namespace

TEST_F(Interact, OnNatronARightClickPassesToTheHost)
{
	// Q-NATRON-013: the pen-down states no button, so the overlay reads the system's.
	start(HostOptions::natron());
	setSecondaryPointerButtonProbe(&secondaryButtonHeld);
	EXPECT_EQ(instance_->overlayPenDown({55, 55}), kOfxStatReplyDefault);
	EXPECT_EQ(instance_->editDepth(), 0);
	setSecondaryPointerButtonProbe(nullptr);
	EXPECT_EQ(instance_->overlayPenDown({55, 55}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenUp({55, 55}), kOfxStatOK);
}

TEST_F(Interact, APenDownDuringADragEndsTheDragTheHostLeftOpen)
{
	start();
	EXPECT_EQ(instance_->overlayPenDown({55, 55}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenMotion({58, 57}), kOfxStatOK);
	EXPECT_EQ(instance_->editDepth(), 1);
	// The pen-up never arrives. The next press ends the first drag and starts its own.
	EXPECT_EQ(instance_->overlayPenDown({58, 57}), kOfxStatOK);
	EXPECT_EQ(instance_->editDepth(), 1);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{53, 52}));
	EXPECT_EQ(instance_->overlayPenMotion({60, 60}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenUp({60, 60}), kOfxStatOK);
	EXPECT_EQ(instance_->editDepth(), 0);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{55, 55}));
}

TEST_F(Interact, AParameterChangeAsksForARedraw)
{
	// Q-RESOLVE-057: a parameter that renders nothing would leave the old overlay on the screen.
	start();
	ASSERT_TRUE(instance_->hasOverlay());
	const int before = instance_->overlayRedrawRequests();
	EXPECT_EQ(instance_->instanceChanged("radius"), kOfxStatOK);
	EXPECT_EQ(instance_->overlayRedrawRequests(), before + 1);
	EXPECT_EQ(instance_->instanceChanged("radius", 0, kOfxChangePluginEdited), kOfxStatOK);
	EXPECT_EQ(instance_->overlayRedrawRequests(), before + 2);
	// The host redraws for a new time and a new image itself.
	EXPECT_EQ(instance_->instanceChanged("radius", 3, kOfxChangeTime), kOfxStatOK);
	EXPECT_EQ(instance_->clipChanged(kOfxImageEffectSimpleSourceClipName), kOfxStatOK);
	EXPECT_EQ(instance_->overlayRedrawRequests(), before + 2);
}

TEST_F(Interact, AParameterChangeRedrawsOnlyTheOverlaysOfItsInstance)
{
	start();
	const std::unique_ptr<Instance> other = host_->createInstance(kOfxImageEffectContextFilter, Project{});
	ASSERT_NE(other, nullptr);
	ASSERT_TRUE(other->hasOverlay());
	EXPECT_EQ(other->instanceChanged("radius"), kOfxStatOK);
	EXPECT_EQ(other->overlayRedrawRequests(), 1);
	EXPECT_EQ(instance_->overlayRedrawRequests(), 0);
}

TEST_F(Interact, FallsBackToTheOpenGLInteractWithoutTheDrawSuite)
{
	HostOptions options = HostOptions::nuke();
	start(options);
	EXPECT_EQ(instance_->overlayVersion(), 1);
	EXPECT_NE(host_->descriptorProps()->getPointer(kOfxImageEffectPluginPropOverlayInteractV1), nullptr);
	// Without a GL context the kit draws nothing the mini host can see; the action still succeeds.
	EXPECT_EQ(instance_->overlayDraw(), kOfxStatOK);
	EXPECT_TRUE(instance_->drawCalls().empty());
	// Q-NUKE-005: the host draws its own handle for the point, so the center's parts stand
	// down; the circle body is not a point handle and still drags.
	EXPECT_EQ(instance_->overlayPenDown({50, 50}), kOfxStatOK);
	EXPECT_EQ(instance_->overlayPenUp({52, 50}), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{52, 50}));
}

namespace {

std::vector<std::string>& glLog()
{
	static std::vector<std::string> log;
	return log;
}

template <typename... Args>
void glRecord(const char* op, Args... args)
{
	std::ostringstream text;
	text << op;
	((text << ' ' << args), ...);
	glLog().push_back(text.str());
}

/*! A table that records every call. `current` is what it reports for the context. */
GlFunctions recordingGl(bool current)
{
	GlFunctions table;
	table.begin = [](unsigned mode) { glRecord("begin", mode); };
	table.end = []() { glRecord("end"); };
	table.vertex2d = [](double x, double y) { glRecord("vertex", x, y); };
	table.color4f = [](float r, float g, float b, float a) { glRecord("color", r, g, b, a); };
	table.lineWidth = [](float width) { glRecord("width", width); };
	table.enable = [](unsigned capability) { glRecord("enable", capability); };
	table.disable = [](unsigned capability) { glRecord("disable", capability); };
	table.lineStipple = [](int factor, unsigned short pattern) { glRecord("stipple", factor, pattern); };
	table.matrixMode = [](unsigned mode) { glRecord("matrix", mode); };
	if (current) {
		table.hasCurrentContext = []() { return true; };
	} else {
		table.hasCurrentContext = []() { return false; };
	}
	return table;
}

void drawEverything(GlDrawKit& kit)
{
	kit.setColor({1.0f, 0.5f, 0.25f, 1.0f});
	kit.setLineWidth(0.0f);
	kit.setLineWidth(2.0f);
	kit.setStipple(OverlayStipple::Dash);
	kit.setStipple(OverlayStipple::Solid);
	kit.lines({{0, 0}, {1, 2}});
	kit.lineStrip({{0, 0}, {1, 0}, {1, 1}});
	kit.lineLoop({{0, 0}, {1, 0}, {1, 1}});
	kit.rectangle({0, 0}, {4, 2});
	kit.polygon({{0, 0}, {1, 0}, {0, 1}});
	kit.ellipse({0, 0}, {4, 2});
	kit.text("label", {0, 0}, OverlayTextAlign::Center);
	kit.finish();
}

}  // namespace

TEST(GlDrawKitCalls, DrawThroughTheTableWithACurrentContext)
{
	glLog().clear();
	const GlFunctions table = recordingGl(true);
	GlDrawKit kit(&table);
	ASSERT_TRUE(kit.active());
	kit.setColor({1.0f, 0.5f, 0.25f, 1.0f});
	kit.setLineWidth(0.0f);
	kit.setLineWidth(2.0f);
	kit.setStipple(OverlayStipple::Dash);
	kit.setStipple(OverlayStipple::Dot);
	kit.setStipple(OverlayStipple::AltDash);
	kit.setStipple(OverlayStipple::DotDash);
	kit.setStipple(OverlayStipple::Solid);
	kit.lines({{0, 0}, {1, 2}});
	kit.lineStrip({{0, 0}, {1, 0}});
	kit.lineLoop({{3, 4}});
	kit.rectangle({0, 0}, {4, 2});
	kit.polygon({{5, 6}});
	kit.text("label", {0, 0}, OverlayTextAlign::Center);
	const std::vector<std::string> expected{
	    "color 1 0.5 0.25 1",
	    "width 1",
	    "width 2",
	    "enable 2852", "stipple 1 61680",
	    "enable 2852", "stipple 1 43690",
	    "enable 2852", "stipple 1 3855",
	    "enable 2852", "stipple 1 58596",
	    "disable 2852",
	    "begin 1", "vertex 0 0", "vertex 1 2", "end",
	    "begin 3", "vertex 0 0", "vertex 1 0", "end",
	    "begin 2", "vertex 3 4", "end",
	    "begin 7", "vertex 0 0", "vertex 4 0", "vertex 4 2", "vertex 0 2", "end",
	    "begin 9", "vertex 5 6", "end",
	};
	EXPECT_EQ(glLog(), expected);

	glLog().clear();
	kit.ellipse({0, 0}, {4, 2});
	ASSERT_EQ(glLog().size(), 50u);
	EXPECT_EQ(glLog().front(), "begin 2");
	EXPECT_EQ(glLog()[1], "vertex 4 1");
	EXPECT_EQ(glLog().back(), "end");

	// Q-NUKE-011: drawing ends with the stipple off and the modelview matrix mode current.
	glLog().clear();
	kit.finish();
	EXPECT_EQ(glLog(), (std::vector<std::string>{"disable 2852", "matrix 5888"}));
}

TEST(GlDrawKitCalls, DrawNothingWithoutAContextOrACompleteTable)
{
	glLog().clear();
	const GlFunctions noContext = recordingGl(false);
	GlDrawKit idle(&noContext);
	EXPECT_FALSE(idle.active());
	drawEverything(idle);

	GlFunctions incomplete = recordingGl(true);
	incomplete.matrixMode = nullptr;
	GlDrawKit partial(&incomplete);
	EXPECT_FALSE(partial.active());
	drawEverything(partial);

	GlDrawKit none(nullptr);
	EXPECT_FALSE(none.active());
	drawEverything(none);
	EXPECT_TRUE(glLog().empty());
	EXPECT_EQ(none.standardColor(OverlayColorRole::Selected).a, RecordingDrawKit().standardColor(OverlayColorRole::Selected).a);
}

TEST_F(Interact, HostsWithoutOverlaysOrEffectsWithoutControlsGetNone)
{
	HostOptions none = HostOptions::spec();
	none.supportsOverlays = false;
	start(none);
	EXPECT_FALSE(instance_->hasOverlay());
	EXPECT_EQ(instance_->overlayDraw(), kOfxStatErrBadHandle);
	EXPECT_EQ(instance_->overlayPenDown({1, 1}), kOfxStatErrBadHandle);
	instance_.reset();
	host_.reset();
	PluginRegistry::instance().clear();
	start(HostOptions::spec(), false);
	EXPECT_FALSE(instance_->hasOverlay());
	EXPECT_EQ(host_->descriptorProps()->getPointer(kOfxImageEffectPluginPropOverlayInteractV2), nullptr);
	EXPECT_EQ(seen().creates, 0);
}

TEST_F(Interact, FillsWithLinesWhereTheHostDrawsOutlines)
{
	// Q-RESOLVE-060: Resolve draws a rectangle and a polygon as their outlines.
	start(HostOptions::resolve21());
	ASSERT_EQ(instance_->overlayDraw(0, {2.0, 2.0}), kOfxStatOK);
	const std::vector<DrawCall>& calls = instance_->drawCalls();
	EXPECT_EQ(count(calls, "polygon"), 0u);
	EXPECT_EQ(count(calls, "rect"), 0u);
	const auto fill = std::find_if(calls.begin(), calls.end(), [](const DrawCall& call) { return call.op == "lines" && call.points.size() > 8; });
	ASSERT_NE(fill, calls.end());
	EXPECT_EQ(fill->points.size() % 2, 0u);
	for (std::size_t i = 0; i + 1 < fill->points.size(); i += 2) {
		EXPECT_EQ(fill->points[i].y, fill->points[i + 1].y);
		EXPECT_LE(fill->points[i].x, fill->points[i + 1].x);
		if (i > 0) {
			EXPECT_NEAR(fill->points[i].y - fill->points[i - 1].y, 2.0, 1e-9) << "one line for each screen pixel";
		}
	}
}

namespace {

/*! A draw suite that records what a kit asks for. */
struct RecordingSuite {
	std::vector<OfxPointD> lines;
	std::vector<float> widths;
	int others{0};
	static RecordingSuite& of(OfxDrawContextHandle context) { return *reinterpret_cast<RecordingSuite*>(context); }
	static OfxStatus setLineWidth(OfxDrawContextHandle context, float width)
	{
		of(context).widths.push_back(width);
		return kOfxStatOK;
	}
	static OfxStatus draw(OfxDrawContextHandle context, OfxDrawPrimitive primitive, const OfxPointD* points, int count)
	{
		if (primitive == kOfxDrawPrimitiveLines) {
			of(context).lines.assign(points, points + count);
		} else {
			++of(context).others;
		}
		return kOfxStatOK;
	}
};

}  // namespace

TEST(InteractFill, LiesOnOneGridAndKeepsTheLineWidth)
{
	OfxDrawSuiteV1 suite{};
	suite.setLineWidth = &RecordingSuite::setLineWidth;
	suite.draw = &RecordingSuite::draw;
	RecordingSuite seen;
	DrawSuiteKit kit(&suite, &seen);
	const auto rows = [&] {
		std::vector<double> out;
		for (std::size_t i = 0; i < seen.lines.size(); i += 2) {
			out.push_back(seen.lines[i].y);
		}
		return out;
	};
	kit.rectangle({0, 0}, {10, 3});
	EXPECT_EQ(seen.others, 1) << "a new kit leaves the filling to the host";
	kit.fillWithLines(1);
	kit.setLineWidth(4);
	kit.rectangle({10, 2.6}, {0, 0});
	EXPECT_EQ(rows(), (std::vector<double>{0.5, 1.5, 2.5}));
	EXPECT_EQ(seen.lines[0].x, 0);
	EXPECT_EQ(seen.lines[1].x, 10);
	EXPECT_EQ(seen.widths, (std::vector<float>{4, 1, 4}));
	kit.rectangle({0, 2.6}, {10, 5});
	EXPECT_EQ(rows(), (std::vector<double>{3.5, 4.5})) << "the next shape goes on where the first one ended";
	kit.rectangle({0, 1.6}, {10, 1.8});
	EXPECT_EQ(rows().size(), 1u) << "a shape between two rows still shows";
	// A polygon with a notch has two segments in a row.
	kit.polygon({{0, 0}, {10, 0}, {10, 4}, {5, 1}, {0, 4}});
	EXPECT_EQ(rows(), (std::vector<double>{0.5, 1.5, 1.5, 2.5, 2.5, 3.5, 3.5}));
	seen.lines.clear();
	kit.polygon({{0, 0}, {1, 1}});
	kit.rectangle({0, 0}, {1, std::numeric_limits<double>::infinity()});
	EXPECT_TRUE(seen.lines.empty());
	EXPECT_EQ(seen.others, 1);
}

TEST(InteractArgs, ReadsAndClampsTheProperties)
{
	PropSet props;
	props.setDouble(kOfxPropTime, 3.0);
	props.setDoubles(kOfxImageEffectPropRenderScale, {0.5, 0.5});
	props.setDoubles(kOfxInteractPropPixelScale, {0.0, 2.0});
	props.setDoubles(kOfxInteractPropPenPosition, {10.0, 20.0});
	props.setInts(kOfxInteractPropPenViewportPosition, {10, 20});
	props.setDouble(kOfxInteractPropPenPressure, 0.5);
	props.setDoubles(kOfxInteractPropBackgroundColour, {0.1, 0.2, 0.3});
	props.setDouble(kInteractPropScreenPixelRatio, 0.0);
	props.setInt(kOfxPropKeySym, kOfxKey_a);
	props.setString(kOfxPropKeyString, "a");
	const InteractArgs args = readInteractArgs(PropertySet(PropSet::suite(), props.handle()));
	EXPECT_EQ(args.time, 3.0);
	EXPECT_EQ(args.renderScale, (Point2D{0.5, 0.5}));
	EXPECT_EQ(args.pixelScale, (Point2D{1.0, 2.0}));  // a zero scale reads as 1
	EXPECT_EQ(args.penPosition, (Point2D{10, 20}));
	EXPECT_EQ(args.penPressure, 0.5);
	EXPECT_FLOAT_EQ(args.background.g, 0.2f);
	EXPECT_EQ(args.screenPixelRatio, 1.0);  // Q-OFX-ANY-012
	EXPECT_EQ(args.keySymbol, kOfxKey_a);
	EXPECT_EQ(args.keyString, "a");
	EXPECT_EQ(args.drawContext, nullptr);
	props.setDouble(kInteractPropScreenPixelRatio, 2.0);
	EXPECT_EQ(readInteractArgs(PropertySet(PropSet::suite(), props.handle())).screenPixelRatio, 2.0);
	PropSet empty;
	const InteractArgs defaults = readInteractArgs(PropertySet(PropSet::suite(), empty.handle()));
	EXPECT_EQ(defaults.pixelScale, (Point2D{1, 1}));
	EXPECT_EQ(defaults.renderScale, (Point2D{1, 1}));
	EXPECT_EQ(defaults.penPressure, 1.0);
	// Q-NATRON-013: a pressure outside 0...1 reads as 1.
	props.setDouble(kOfxInteractPropPenPressure, 1796547833.65);
	EXPECT_EQ(readInteractArgs(PropertySet(PropSet::suite(), props.handle())).penPressure, 1.0);
	// Q-OFX-ANY-005: the macOS mapping swaps Command and Control.
	OverlayModifier modifier{};
	EXPECT_TRUE(interactModifierForKey(kOfxKey_Control_L, false, modifier));
	EXPECT_EQ(modifier, OverlayModifier::Control);
	EXPECT_TRUE(interactModifierForKey(kOfxKey_Control_R, true, modifier));
	EXPECT_EQ(modifier, OverlayModifier::Command);
	EXPECT_TRUE(interactModifierForKey(kOfxKey_Meta_L, true, modifier));
	EXPECT_EQ(modifier, OverlayModifier::Control);
	EXPECT_TRUE(interactModifierForKey(kOfxKey_Super_R, false, modifier));
	EXPECT_EQ(modifier, OverlayModifier::Command);
	EXPECT_TRUE(interactModifierForKey(kOfxKey_Alt_R, false, modifier));
	EXPECT_EQ(modifier, OverlayModifier::Alt);
	EXPECT_FALSE(interactModifierForKey(kOfxKey_a, false, modifier));
}

namespace {

constexpr ParameterId kShape = 200;

PathData twoVertexPath()
{
	const Point2D locations[] = {{20, 20}, {120, 20}};
	return PathData::fromLocations(locations, false);
}

class PathEffect final : public Effect {
public:
	std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) override
	{
		auto control = std::make_unique<OverlayControl>(parameters);
		control->addPart(std::make_unique<PathPart>(1, kShape, PathPartOption::VertexHandles | PathPartOption::Editable));
		return control;
	}
	Error render(RenderContext&) override { return Error::none(); }
};

PathData shapeOf(const Instance& instance)
{
	Bytes bytes;
	PathData path;
	EXPECT_TRUE(base64Decode(instance.param("shape")->stringValueAt(0), bytes));
	EXPECT_TRUE(PathData::decode(bytes, path).ok());
	return path;
}

}  // namespace

TEST(InteractPath, APathInACustomParameterEditsInsideOneEdit)
{
	PluginRegistry::instance().clear();
	EffectManifest m = overlayManifest(true);
	m.identity.ofxId = "com.belisoful.ofxgrip.pathtest";
	m.identity.uuid = "44444444-4444-4444-8444-444444444444";
	ParameterSpec shape;
	shape.id = kShape;
	shape.key = "shape";
	shape.type = ParameterType::Custom;
	shape.label = "Shape";
	shape.defaultValue = Value(base64Encode(twoVertexPath().encode()));
	m.parameters.push_back(shape);
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<PathEffect>>(m));
	ASSERT_GE(index, 0);
	{
		MiniHost host(HostOptions::spec());
		ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/path.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host.describe(), kOfxStatOK);
		Project project;
		project.width = 200;
		project.height = 100;
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
		ASSERT_NE(instance, nullptr);
		ASSERT_EQ(shapeOf(*instance).vertices().size(), 2u);

		// A segment press inserts a vertex inside the edit the drag then continues.
		EXPECT_EQ(instance->overlayPenDown({70, 22}), kOfxStatOK);
		EXPECT_EQ(instance->editDepth(), 1);
		ASSERT_EQ(shapeOf(*instance).vertices().size(), 3u);
		EXPECT_EQ(shapeOf(*instance).vertices()[1].location, (Point2D{70, 20}));
		EXPECT_EQ(instance->overlayPenMotion({70, 40}), kOfxStatOK);
		EXPECT_EQ(instance->overlayPenUp({70, 40}), kOfxStatOK);
		EXPECT_EQ(instance->editDepth(), 0);
		EXPECT_EQ(shapeOf(*instance).vertices()[1].location, (Point2D{70, 40}));

		// The Delete key removes the selected vertex.
		EXPECT_EQ(instance->overlayKeyDown(kOfxKey_Delete), kOfxStatOK);
		EXPECT_EQ(shapeOf(*instance).vertices().size(), 2u);
		EXPECT_EQ(instance->overlayKeyDown(kOfxKey_Delete), kOfxStatReplyDefault);

		// A miss opens no edit.
		EXPECT_EQ(instance->overlayPenDown({70, 90}), kOfxStatReplyDefault);
		EXPECT_EQ(instance->editDepth(), 0);
		EXPECT_EQ(instance->overlayPenUp({70, 90}), kOfxStatReplyDefault);
	}
	PluginRegistry::instance().clear();
}
