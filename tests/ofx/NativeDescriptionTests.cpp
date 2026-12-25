// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The native description: parameter and clip declarations, their checks, and the identifiers.
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>
#include <ofxgrip/ofx/effect/Lowering.hpp>

#include <gtest/gtest.h>

#include <functional>

using namespace ofxgrip;

namespace {

HostProfile plainHost()
{
	HostProfile host;
	host.apiVersionMajor = 1;
	host.apiVersionMinor = 5;
	host.suites.parametric = true;
	host.capabilities.supportsStrChoice = true;
	return host;
}

/*! The error code `declare` ends in. */
ErrorCode outcome(const std::function<void(ContextDescriptor&)>& declare, EffectKind kind = EffectKind::Filter)
{
	const HostProfile host = plainHost();
	ParameterIds ids;
	ContextDescriptor context(kind, host, ids);
	declare(context);
	return context.finish().code();
}

}  // namespace

TEST(NativeParameters, ABuilderFillsTheDeclaration)
{
	ParameterIds ids;
	ParamSetDescriptor set(ids);
	const GroupParam group = set.addGroup("look").open(false);
	const DoubleParam gain = set.addDouble("gain").id(7).label("Gain").hint("Brightness").scriptName("g").parent(group).defaultValue(1.5).range(0, 4).displayRange(0, 2).increment(0.1).digits(2).doubleType(DoubleType::Scale).animates(false).canUndo(false).persistent(false).evaluateOnChange(false).cacheInvalidation(CacheInvalidation::All).secret().enabled(false);
	const Integer2DParam grid = set.addInteger2D("grid").defaultValue({2, 3}).range({1, 1}, {8, 9}).dimensionLabels({"Columns", "Rows"});
	ASSERT_TRUE(set.finish().ok());
	EXPECT_EQ(gain.id, 7u);
	EXPECT_GE(grid.id, kParameterIdAssignedFirst);
	const ParamDeclaration* d = set.find("gain");
	ASSERT_NE(d, nullptr);
	EXPECT_EQ(d->parent, "look");
	EXPECT_EQ(d->scriptName, "g");
	EXPECT_EQ(d->defaultValue.toDouble(), 1.5);
	EXPECT_EQ(d->maximum, std::vector<double>{4});
	EXPECT_EQ(d->displayMaximum, std::vector<double>{2});
	EXPECT_EQ(d->invalidation, CacheInvalidation::All);
	EXPECT_EQ(d->animates, std::optional<bool>(false));
	EXPECT_TRUE(d->secret);
	EXPECT_FALSE(d->enabled || d->canUndo || d->persistent || d->evaluateOnChange);
	EXPECT_EQ(set.find("grid")->maximum, (std::vector<double>{8, 9}));
	EXPECT_EQ(set.find("nothing"), nullptr);
}

TEST(NativeParameters, AMistakeInADeclarationIsReported)
{
	using C = ContextDescriptor;
	EXPECT_EQ(outcome([](C& c) { c.params().addDouble(""); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addDouble("ofxgrip_mine"); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addDouble(kParamTransition); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addDouble("a"); c.params().addString("a"); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addDouble("a").range(2, 1); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addDouble("a").displayRange(2, 1); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addDouble("a").parent(GroupParam{{"none", 1}}); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addChoice("a").option("One").defaultIndex(1); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addStrChoice("a").option("x", "X").option("x", "Y"); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addStrChoice("a").option("x", "X").defaultValue("y"); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addParametric("a").curves(0); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addParametric("a").point(1, 0, 0); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addPage("a").child(ParamHandle{"none", 1}); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.params().addPage("a").skipRow().skipColumn(); }), ErrorCode::None);
	// Writing to a rejected declaration is safe, and it gets no identifier.
	EXPECT_EQ(outcome([](C& c) {
		c.params().addDouble("a");
		const DoubleParam again = c.params().addDouble("a").label("Again").defaultValue(2);
		EXPECT_FALSE(again);
	}), ErrorCode::InvalidParameter);
}

TEST(NativeParameters, IdentifiersStayWithTheirNames)
{
	ParameterIds ids;
	EXPECT_TRUE(ids.declare("a", 5).ok());
	EXPECT_TRUE(ids.declare("a", 5).ok());
	EXPECT_FALSE(ids.declare("a", 6).ok());
	EXPECT_FALSE(ids.declare("b", 5).ok());
	EXPECT_FALSE(ids.declare("c", 0).ok());
	EXPECT_FALSE(ids.declare("c", kParameterIdAssignedFirst).ok());
	EXPECT_EQ(ids.resolve("a"), 5u);
	const ParameterId assigned = ids.resolve("d");
	EXPECT_EQ(assigned, kParameterIdAssignedFirst);
	EXPECT_EQ(ids.resolve("d"), assigned);
	EXPECT_NE(ids.resolve("e"), assigned);
	EXPECT_FALSE(ids.declare("d", 9).ok());
}

TEST(NativeParameters, ASnapshotGivesTypedValuesAndCurves)
{
	RenderSnapshotBuilder builder;
	builder.set(1, Value(2.5));
	builder.set(2, Value(Point2D{3, 4}));
	builder.setExtra(curveSamplesKey("curve"), encodeCurveSamples({0, 2}, {{0, 1, 0}, {5, 5, 5}}));
	const RenderSnapshot snapshot = builder.build();
	EXPECT_EQ((DoubleParam{{"a", 1}}).in(snapshot), 2.5);
	EXPECT_EQ((Integer2DParam{{"b", 2}}).in(snapshot), (Integer2D{3, 4}));
	EXPECT_EQ((DoubleParam{{"c", 3}}).in(snapshot, 9), 9);
	EXPECT_EQ((StringParam{{"a", 1}}).in(snapshot, "text"), "text");
	const ParametricParam curve{{"curve", 4}};
	EXPECT_DOUBLE_EQ(curve.in(snapshot, 0, 0.5), 0.5);
	EXPECT_DOUBLE_EQ(curve.in(snapshot, 0, 1), 1);
	EXPECT_DOUBLE_EQ(curve.in(snapshot, 0, 9), 0);
	EXPECT_DOUBLE_EQ(curve.in(snapshot, 1, -3), 5);
	// A curve the snapshot lacks is OpenFX's default, the identity.
	EXPECT_DOUBLE_EQ(curve.in(snapshot, 2, 0.25), 0.25);
	EXPECT_DOUBLE_EQ((ParametricParam{{"other", 5}}).in(snapshot, 0, 0.75), 0.75);
	EXPECT_FALSE(curveSampleAt(Bytes{1, 2, 3}, 0, 0));
}

TEST(NativeClips, EachContextSuppliesTheClipsOpenFXRequires)
{
	const HostProfile host = plainHost();
	ParameterIds ids;
	const auto names = [&](EffectKind kind) {
		ContextDescriptor context(kind, host, ids);
		EXPECT_TRUE(context.finish().ok());
		return context.clipNames();
	};
	EXPECT_EQ(names(EffectKind::Filter), std::vector<std::string>{"Source"});
	EXPECT_EQ(names(EffectKind::Generator), std::vector<std::string>{});
	EXPECT_EQ(names(EffectKind::General), std::vector<std::string>{});
	EXPECT_EQ(names(EffectKind::Retimer), std::vector<std::string>{"Source"});
	EXPECT_EQ(names(EffectKind::Transition), (std::vector<std::string>{"SourceFrom", "SourceTo"}));
	EXPECT_EQ(names(EffectKind::Paint), (std::vector<std::string>{"Source", "Brush"}));
}

TEST(NativeClips, AMistakeInAClipIsReported)
{
	using C = ContextDescriptor;
	EXPECT_EQ(outcome([](C& c) { c.addClip("Mask").mask().components({Components::Alpha}); }), ErrorCode::None);
	EXPECT_EQ(outcome([](C& c) { c.addClip("Mask").optional(false); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.addClip("Extra"); }, EffectKind::General), ErrorCode::None);
	EXPECT_EQ(outcome([](C& c) { c.addClip("Source"); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.addClip(kClipOutput); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.clip("Nothing").label("x"); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.clip("Source").optional(); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.clip("Source").components({}); }), ErrorCode::InvalidParameter);
	EXPECT_EQ(outcome([](C& c) { c.clip("Brush").components({Components::RGBA}); }, EffectKind::Paint), ErrorCode::InvalidParameter);
}

TEST(NativeLowering, TheHostDecidesTheStoredType)
{
	HostProfile host = plainHost();
	EXPECT_EQ(hostParamType(ParamType::Parametric, host), ParamType::Parametric);
	EXPECT_EQ(hostParamType(ParamType::Blob, host), ParamType::Blob);
	EXPECT_EQ(hostParamType(ParamType::StrChoice, host), ParamType::StrChoice);
	EXPECT_EQ(hostParamType(ParamType::Integer2D, host), ParamType::Integer2D);
	host.apiVersionMinor = 4;
	host.suites.parametric = false;
	host.capabilities.supportsStrChoice = false;
	EXPECT_EQ(hostParamType(ParamType::Parametric, host), std::nullopt);
	EXPECT_EQ(hostParamType(ParamType::Blob, host), std::nullopt);
	EXPECT_NE(hostParamType(ParamType::StrChoice, host), ParamType::StrChoice);
	ParamDeclaration d;
	d.type = ParamType::PushButton;
	EXPECT_FALSE(paramAnimates(d, host));
	d.type = ParamType::Double;
	EXPECT_TRUE(paramAnimates(d, host));
	d.animates = false;
	EXPECT_FALSE(paramAnimates(d, host));
}
