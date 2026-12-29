// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Sample.hpp"

#include <gtest/gtest.h>

#include <cmath>

using namespace sample;

namespace {

/*! The developer messages of a declaration's problems. */
std::vector<std::string> problemsOf(const std::function<void(ParamDeclarations&)>& declare)
{
	ParamDeclarations params;
	declare(params);
	std::vector<Error> problems;
	(void)ParamTable::build(std::move(params), problems);
	std::vector<std::string> out;
	for (const Error& problem : problems) {
		out.push_back(problem.developerMessage());
	}
	return out;
}

std::vector<std::string> problemsOf(const std::function<void(EffectDescriptor&)>& change)
{
	EffectDescriptor descriptor;
	descriptor.name = "Soften";
	descriptor.matchName = "com.example.soften";
	descriptor.category = "Samples";
	change(descriptor);
	std::vector<std::string> out;
	for (const Error& problem : checkDescriptor(descriptor)) {
		out.push_back(problem.developerMessage());
	}
	return out;
}

using Messages = std::vector<std::string>;
using Declare = std::function<void(ParamDeclarations&)>;
using Change = std::function<void(EffectDescriptor&)>;

}  // namespace

TEST(Declaration, AValidEffectIsAccepted)
{
	const Declared sample = declare();
	ASSERT_NE(sample.declaration, nullptr);
	EXPECT_EQ(sample.declaration->params().specs().size(), 14U);
	EXPECT_EQ(sample.declaration->descriptor().name, "Everything");
}

TEST(Declaration, AnInvalidEffectIsNotMadeAndListsEveryProblem)
{
	class Wrong : public Effect {
		void setup(EffectDescriptor& descriptor) override { descriptor.name = "Wrong"; }
		void declareParams(ParamDeclarations& params) override { params.angle(0, "Angle"); }
	};
	std::vector<Error> problems;
	EXPECT_EQ(EffectDeclaration::make([] { return std::make_unique<Wrong>(); }, problems), nullptr);
	EXPECT_EQ(problems.size(), 3U);
}

TEST(Declaration, TheHandlesCarryTheDiskIds)
{
	const Declared sample = declare();
	EXPECT_EQ(sample.effect->radius.id, 1U);
	EXPECT_EQ(sample.effect->gradient.id, 11U);
	const ParamSpec& radius = *sample.declaration->params().find(1);
	EXPECT_EQ(radius.max, 1000);
	EXPECT_EQ(radius.sliderMax, 100);
	EXPECT_EQ(radius.defaultValue, Value(10.0));
	EXPECT_EQ(sample.declaration->params().find(3)->defaultValue, Value(3));
	EXPECT_EQ(sample.declaration->params().find(12)->label, "Reset");
}

TEST(Declaration, WrongDiskIdsAreNamed)
{
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(0, "A"); })), Messages{"the disk ID is not 1 to 9999"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(10000, "A"); })), Messages{"the disk ID is not 1 to 9999"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(9998, "A"); })), Messages{"the disk IDs 9991 to 9999 belong to the framework"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(1, "A"); p.angle(1, "B"); })), Messages{"the disk ID is used twice"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(4, "A"); p.retired(4); })), Messages{"the disk ID is retired"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.topic(4, 4, "T", {}); })), Messages{"the disk ID is used twice"});
}

TEST(Declaration, WrongNamesAreNamed)
{
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(1, ""); })), Messages{"the name is empty"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(1, std::string(32, 'x')); })), Messages{"the name is longer than 31 bytes"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(1, "a\nb"); })), Messages{"the name holds a control character"});
	EXPECT_TRUE(problemsOf(Declare([](auto& p) { p.angle(1, std::string(31, 'x')); })).empty());
}

TEST(Declaration, WrongSlidersAreNamed)
{
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.floatSlider(1, "A").range(5, 5); })), Messages{"the range is empty or not finite"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.floatSlider(1, "A").range(0, INFINITY); })), Messages{"the range is empty or not finite"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.floatSlider(1, "A").range(0, 5).slider(0, 6); })), Messages{"the slider's range is empty or leaves the parameter's range"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.floatSlider(1, "A").range(1, 5); })), Messages{"the default lies outside the range"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.floatSlider(1, "A").precision(5); })), Messages{"the precision is not 0 to 4 decimals"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.integerSlider(1, "A").range(0, 2.5); })), Messages{"the range of an integer slider has a fraction"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.integerSlider(1, "A").range(0, 2e7); })),
	          Messages{"the range of an integer slider passes 16777216, where After Effects loses whole numbers"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.angle(1, "A").defaultValue(std::nan("")); })), Messages{"the default is not a finite number"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.color(1, "A").defaultValue(RGB{2, 0, 0}); })), Messages{"the default color is not 0 to 1"});
}

TEST(Declaration, WrongPopupsAreNamed)
{
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.popup(1, "A", {}); })), Messages{"the popup has no entry"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.popup(1, "A", {PopupEntry::separator()}); })), Messages{"the popup has no entry"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.popup(1, "A", {{"a", "A"}, {"a", "B"}}); })), Messages{"two popup entries have the key a"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.popup(1, "A", {{"a", "A"}, {"", "B"}}); })), Messages{"a popup entry has no key or no label"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.popup(1, "A", {{"a", "A|B"}}); })), Messages{"the label \"A|B\" holds a mark that After Effects reads as part of the menu"});
	EXPECT_EQ(problemsOf(Declare([](auto& p) { p.popup(1, "A", {{"a", "A"}}).defaultEntry("b"); })), Messages{"the default names no entry"});
}

TEST(Declaration, WrongDescriptorsAreNamed)
{
	EXPECT_TRUE(problemsOf(Change([](EffectDescriptor&) {})).empty());
	EXPECT_EQ(problemsOf(Change([](auto& d) { d.name.clear(); })), Messages{"the name is empty"});
	EXPECT_EQ(problemsOf(Change([](auto& d) { d.matchName = std::string(32, 'm'); })), Messages{"the match name is longer than 31 bytes"});
	EXPECT_EQ(problemsOf(Change([](auto& d) { d.supportUrl = std::string(256, 'u'); })), Messages{"the support URL is longer than 255 bytes"});
	EXPECT_EQ(problemsOf(Change([](auto& d) { d.supportUrl = std::string(255, 'u'); })), Messages{});
	EXPECT_EQ(problemsOf(Change([](auto& d) { d.matchName = "Gl\xC3\xBChen"; })), Messages{"the match name holds a character outside ASCII"});
	EXPECT_EQ(problemsOf(Change([](auto& d) {
		          d.rendersOnGpu = true;
		          d.depth = DeepestDepth::Sixteen;
	          })),
	          Messages{"the effect renders on the GPU and does not render 32-bit float"});
	EXPECT_EQ(problemsOf(Change([](auto& d) { d.version.minor = 16; })), Messages{"a version field is above the limit of 127.15.15 build 511"});
}

TEST(ParamSpec, AcceptBringsAValueIntoTheType)
{
	const Declared sample = declare();
	const ParamTable& params = sample.declaration->params();
	EXPECT_EQ(params.find(1)->accept(Value(5000)).value(), Value(1000.0));
	EXPECT_EQ(params.find(2)->accept(Value(3.6)).value(), Value(4));
	EXPECT_EQ(params.find(5)->accept(Value(1)).value(), Value(true));
	EXPECT_EQ(params.find(4)->accept(Value(RGBA{1, 0, 0, 0.5})).value(), Value(RGB{1, 0, 0}));
	EXPECT_EQ(params.find(3)->accept(Value(1)).value(), Value(1));
	EXPECT_FALSE(params.find(3)->accept(Value(2)).ok()) << "a separator is no choice";
	EXPECT_FALSE(params.find(3)->accept(Value(4)).ok());
	EXPECT_FALSE(params.find(1)->accept(Value(std::nan(""))).ok());
	EXPECT_FALSE(params.find(1)->accept(Value(std::string("5"))).ok());
	EXPECT_FALSE(params.find(7)->accept(Value(1.0)).ok());
	EXPECT_FALSE(params.find(8)->accept(Value(1.0)).ok());
	EXPECT_FALSE(params.find(4)->accept(Value(1.0)).ok());
	EXPECT_FALSE(params.find(9)->accept(Value(1.0)).ok());
}

TEST(ParamSpec, AStoredPopupPlaceWithoutAnEntryGivesTheDefaultEntry)
{
	const Declared sample = declare();
	const ParamSpec& mode = *sample.declaration->params().find(3);
	for (const int place : {-1, 0, 2, 100}) {
		ASSERT_TRUE(mode.acceptStored(Value(place)).ok()) << place;
		EXPECT_EQ(mode.acceptStored(Value(place)).value(), Value(3)) << place;
		EXPECT_FALSE(mode.accept(Value(place)).ok()) << place;
	}
	EXPECT_EQ(mode.acceptStored(Value(1)).value(), Value(1));
	EXPECT_FALSE(mode.acceptStored(Value(std::string("soft"))).ok());
}

TEST(PopupEntry, ALabelBecomesOneRowOfAnyHostsMenu)
{
	EXPECT_EQ(popupLabel("Soft"), "Soft");
	EXPECT_EQ(popupLabel("Weich | Zart"), "Weich / Zart");
	EXPECT_EQ(popupLabel("(- Hart"), " (- Hart");
}

TEST(ParamSpec, PointDefaultsArePercentagesOfTheLayer)
{
	const Declared sample = declare();
	const ParamTable& params = sample.declaration->params();
	EXPECT_EQ(params.find(7)->initialValue({200, 100}).value, Value(Point2D{100, 50}));
	EXPECT_EQ(params.find(8)->initialValue({200, 100}).value, Value(Point3D{100, 50, 0}));
	EXPECT_NE(params.find(11)->initialValue({200, 100}).arbitrary, nullptr);
}

TEST(ParamSpec, EveryTypeHasAName)
{
	for (int type = 0; type <= static_cast<int>(ParamType::Button); ++type) {
		EXPECT_NE(toString(static_cast<ParamType>(type)), "Unknown");
	}
}

TEST(ArbitraryType, AValueInterpolatesWhenItsTypeCan)
{
	const ArbitraryTypeOf<Gradient> type;
	const Gradient a{0, 1};
	const Gradient b{1, 3};
	EXPECT_TRUE(type.interpolates());
	EXPECT_EQ(*static_cast<const Gradient*>(type.interpolate(&a, &b, 0.5).get()), (Gradient{0.5, 2}));
}

TEST(ArbitraryType, AnotherValueHoldsUntilTheNextKey)
{
	const ArbitraryTypeOf<Note> type;
	const Note a{"a"};
	const Note b{"b"};
	EXPECT_FALSE(type.interpolates());
	EXPECT_EQ(*static_cast<const Note*>(type.interpolate(&a, &b, 0.99).get()), a);
	EXPECT_EQ(*static_cast<const Note*>(type.interpolate(&a, &b, 1).get()), b);
}
