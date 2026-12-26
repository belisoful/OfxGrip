// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The About and debug menus on a native effect and on a manifest-based one, through the mini host.
#include <ofxgrip/core/About.hpp>
#include <ofxgrip/core/Debug.hpp>
#include <ofxgrip/ofx/features/About.hpp>
#include <ofxgrip/ofx/features/Debug.hpp>

#include "FeatureRig.hpp"

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

AboutMenu sampleMenu()
{
	AboutMenu menu;
	menu.name = "About Gain";
	menu.mainText = "OfxGrip Gain 1.0";
	AboutEntry site;
	site.label = "Website";
	site.url = "https://example.com/gain";
	site.fallbacks = {"https://example.org/gain"};
	AboutEntry separator;
	separator.kind = AboutEntry::Kind::Separator;
	AboutEntry text;
	text.kind = AboutEntry::Kind::Text;
	text.label = "MIT License";
	AboutEntry dialog;
	dialog.kind = AboutEntry::Kind::Dialog;
	dialog.label = "Credits";
	dialog.dialogText = "Made by Belisoful";
	AboutEntry bare;
	bare.kind = AboutEntry::Kind::Dialog;
	bare.label = "Bare";
	AboutEntry empty;
	empty.label = "Nowhere";
	menu.entries = {site, separator, text, dialog, bare, empty};
	return menu;
}

/*! Records the links in place of the browser. The first `failing` of them fail. */
class RecordedAbout final : public About {
public:
	using About::About;
	std::vector<std::string> tried;
	std::size_t failing{0};

protected:
	bool openLink(ImageEffect&, const std::string& url) override
	{
		tried.push_back(url);
		return tried.size() > failing;
	}
};

RecordedAbout* gAbout = nullptr;
Debug* gDebug = nullptr;

void nativeAbout(ContextDescriptor& context)
{
	context.params().addDouble("gain").defaultValue(1).range(0, 2);
	gAbout = &context.add<RecordedAbout>(sampleMenu());
}

void nativeDebug(ContextDescriptor& context)
{
	context.params().addDouble("gain").defaultValue(1).range(0, 2);
	context.params().addDouble("secret").defaultValue(1).range(0, 2).secret();
	context.params().addDouble("noDebug").defaultValue(1).range(0, 2).secret();
	context.params().addGroup("group").secret();
	gDebug = &context.add<Debug>(std::set<std::string>{"noDebug"});
}

EffectManifest menuManifest()
{
	EffectManifest m;
	m.parameters.push_back(ParameterSpec::floatParam(1, "gain", "Gain", 1, 0, 2));
	m.parameters.push_back(ParameterSpec::floatParam(2, "secret", "Secret", 1, 0, 2).withFlags(HostFlags(HostFlag::Hidden)));
	m.parameters.push_back(ParameterSpec::floatParam(3, "noDebug", "No debug", 1, 0, 2).withFlags(HostFlags(HostFlag::Hidden), AppFlags(AppFlag::NoDebug)));
	m.parameters.push_back(ParameterSpec::floatParam(4, "debugOnly", "Debug only", 1, 0, 2).withFlags(HostFlags(HostFlag::Hidden), AppFlags(AppFlag::InDebugMode)));
	m.parameters.push_back(ParameterSpec::groupParam(5, "group", "Group").withFlags(HostFlags(HostFlag::Hidden)));
	m.about = sampleMenu();
	m.about.entries.pop_back();  // Validation refuses a link without a URL.
	m.properties["debugMenu"] = Value(true);
	return m;
}

int intProp(const FeatureRig& rig, const char* name, const char* property)
{
	return rig.instance->param(name)->props().getInt(property, -1);
}

}  // namespace

TEST(AboutFeature, TheRecordsAndTheRowsAgree)
{
	const AboutMenu menu = sampleMenu();
	const ParameterSpec spec = aboutMenuParameter(menu, 9993, "ofxgrip_about");
	EXPECT_EQ(spec.type, ParameterType::Menu);
	EXPECT_EQ(spec.label, "About Gain");
	EXPECT_EQ(spec.options, About::rows(menu));
	ASSERT_EQ(spec.options.size(), 7u);
	EXPECT_EQ(spec.options[0].label, "OfxGrip Gain 1.0");
	EXPECT_EQ(spec.options[1].label, "Website");
	EXPECT_EQ(spec.options[2].key, "separator1");
	EXPECT_EQ(spec.options[3].label, "MIT License");
	EXPECT_EQ(spec.options[4].label, "Credits...");
	EXPECT_TRUE(spec.hostFlags.has(HostFlag::NotAnimatable));
	EXPECT_TRUE(spec.appFlags.has(AppFlag::NoState));
	EXPECT_FALSE(spec.hasState());
	AboutMenu bare;
	EXPECT_EQ(About::rows(bare)[0].label, "About");
	bare.name.clear();
	EXPECT_EQ(About::label(bare), "About");
}

TEST(AboutFeature, DeclaresItsMenuOnANativeEffect)
{
	NativeRig rig(nativeAbout);
	ASSERT_NE(rig.instance->param("ofxgrip_about"), nullptr);
	EXPECT_EQ(intProp(rig, "ofxgrip_about", kOfxParamPropAnimates), 0);
	EXPECT_EQ(intProp(rig, "ofxgrip_about", kOfxParamPropCanUndo), 0);
	EXPECT_EQ(intProp(rig, "ofxgrip_about", kOfxParamPropPersistant), 0);
	EXPECT_EQ(intProp(rig, "ofxgrip_about", kOfxParamPropEvaluateOnChange), 0);
	EXPECT_EQ(rig.instance->param("ofxgrip_about")->props().getString(kOfxPropLabel), "About Gain");
	EXPECT_EQ(rig.instance->param("ofxgrip_about")->props().dimension(kOfxParamPropChoiceOption), 7);
}

TEST(AboutFeature, RunsThePickedRowAndReturnsToTheFirst)
{
	NativeRig rig(nativeAbout);
	ASSERT_EQ(rig.edit("ofxgrip_about", 1), kOfxStatOK);
	EXPECT_EQ(gAbout->opened(), std::vector<std::string>{"https://example.com/gain"});
	EXPECT_EQ(rig.value("ofxgrip_about"), 0);
	// The fallback opens when the first link fails, and the link is shown when both fail.
	gAbout->tried.clear();
	gAbout->failing = 1;
	rig.edit("ofxgrip_about", 1);
	EXPECT_EQ(gAbout->opened().back(), "https://example.org/gain");
	EXPECT_TRUE(rig.instance->messages().empty());
	gAbout->tried.clear();
	gAbout->failing = 2;
	rig.edit("ofxgrip_about", 1);
	ASSERT_EQ(rig.instance->messages().size(), 1u);
	EXPECT_NE(rig.instance->messages()[0].find("https://example.com/gain"), std::string::npos);
	// A separator and a text do nothing. A dialog shows its text, or its label without one.
	rig.edit("ofxgrip_about", 2);
	rig.edit("ofxgrip_about", 3);
	EXPECT_EQ(rig.instance->messages().size(), 1u);
	rig.edit("ofxgrip_about", 4);
	rig.edit("ofxgrip_about", 5);
	ASSERT_EQ(rig.instance->messages().size(), 3u);
	EXPECT_NE(rig.instance->messages()[1].find("Made by Belisoful"), std::string::npos);
	EXPECT_NE(rig.instance->messages()[2].find("Bare"), std::string::npos);
	// An empty link is never tried.
	gAbout->tried.clear();
	rig.edit("ofxgrip_about", 6);
	EXPECT_TRUE(gAbout->tried.empty());
	EXPECT_EQ(rig.value("ofxgrip_about"), 0);
}

TEST(AboutFeature, IgnoresOtherParametersAndThePluginsOwnWrites)
{
	NativeRig rig(nativeAbout);
	rig.instance->setParam("ofxgrip_about", {1});
	rig.edit("gain", 2);
	rig.instance->instanceChanged("ofxgrip_about", 0, kOfxChangePluginEdited);
	EXPECT_TRUE(gAbout->tried.empty());
	EXPECT_EQ(rig.value("ofxgrip_about"), 1);
}

TEST(AboutFeature, DoesNothingOutsideAnInstance)
{
	RecordedAbout about(sampleMenu());
	about.activate(sampleMenu().entries[0]);
	EXPECT_TRUE(about.tried.empty());
	EXPECT_TRUE(about.opened().empty());
}

TEST(AboutFeature, AManifestEffectHasIt)
{
	ManifestRig rig(menuManifest());
	ASSERT_NE(rig.effect().about(), nullptr);
	EXPECT_EQ(rig.effect().aboutExtension(), rig.effect().about());
	EXPECT_EQ(rig.effect().about()->menu(), menuManifest().about);
	ASSERT_EQ(rig.edit("ofxgrip_about", 4), kOfxStatOK);
	ASSERT_EQ(rig.instance->messages().size(), 1u);
	EXPECT_NE(rig.instance->messages()[0].find("Made by Belisoful"), std::string::npos);
	EXPECT_EQ(rig.value("ofxgrip_about"), 0);
}

TEST(AboutFeature, AnEmptyMenuGivesNone)
{
	EffectManifest none = menuManifest();
	none.about = AboutMenu{};
	ManifestRig rig(none);
	EXPECT_EQ(rig.effect().about(), nullptr);
	EXPECT_EQ(rig.instance->param("ofxgrip_about"), nullptr);
}

TEST(DebugFeature, RevealsAndHidesOnANativeEffect)
{
	NativeRig rig(nativeDebug);
	EXPECT_FALSE(gDebug->debugMode());
	ASSERT_EQ(rig.edit("ofxgrip_debug", 1), kOfxStatOK);
	EXPECT_TRUE(gDebug->debugMode());
	EXPECT_EQ(rig.value("ofxgrip_debug"), 0);
	EXPECT_FALSE(rig.secret("secret"));
	EXPECT_FALSE(rig.secret("group"));
	EXPECT_TRUE(rig.secret("noDebug"));
	EXPECT_EQ(gDebug->revealed(), (std::vector<std::string>{"secret", "group"}));
	ASSERT_EQ(rig.edit("ofxgrip_debug", 2), kOfxStatOK);
	EXPECT_FALSE(gDebug->debugMode());
	EXPECT_TRUE(rig.secret("secret"));
	EXPECT_TRUE(rig.secret("group"));
	EXPECT_TRUE(gDebug->revealed().empty());
	EXPECT_FALSE(rig.secret("gain"));
}

TEST(DebugFeature, AManifestEffectKeepsTheFlaggedAndTheFrameworksParametersHidden)
{
	ManifestRig rig(menuManifest());
	Debug* debug = rig.effect().debug();
	ASSERT_NE(debug, nullptr);
	EXPECT_EQ(rig.effect().debugExtension(), debug);
	ASSERT_EQ(rig.edit("ofxgrip_debug", 1), kOfxStatOK);
	EXPECT_EQ(debug->revealed(), (std::vector<std::string>{"secret", "debugOnly", "group"}));
	EXPECT_FALSE(rig.secret("debugOnly"));
	EXPECT_TRUE(rig.secret("noDebug"));
	EXPECT_TRUE(rig.secret("ofxgrip_state"));
	ASSERT_EQ(rig.edit("ofxgrip_debug", 2), kOfxStatOK);
	EXPECT_TRUE(rig.secret("debugOnly"));
	// The first row, a row of the project size, and the plug-in's own write change nothing.
	rig.edit("ofxgrip_debug", 0);
	rig.edit("ofxgrip_debug", 3);
	EXPECT_EQ(rig.value("ofxgrip_debug"), 0);
	rig.instance->setParam("ofxgrip_debug", {1});
	rig.instance->instanceChanged("ofxgrip_debug", 0, kOfxChangePluginEdited);
	EXPECT_FALSE(debug->debugMode());
	// The calls work without the menu.
	EXPECT_FALSE(debug->reveal());
	EXPECT_FALSE(rig.secret("secret"));
	EXPECT_FALSE(debug->hide());
	EXPECT_TRUE(rig.secret("secret"));
}

TEST(DebugFeature, TheRowsFollowTheLicensing)
{
	const ParameterSpec spec = debugMenuParameter(9994, "ofxgrip_debug");
	EXPECT_EQ(spec.options.size(), 4u);
	EXPECT_EQ(spec.options[3].key, kDebugMenuKeyResetProjectSize);
	EXPECT_TRUE(spec.appFlags.has(AppFlag::NoDebug));
	EXPECT_EQ(debugMenuParameter(9994, "ofxgrip_debug", true).options, Debug::rows(true));
	EXPECT_EQ(Debug::rows(true).size(), 8u);
	Debug debug;
	EXPECT_EQ(debug.reveal().code(), ErrorCode::WrongPhase);
	EXPECT_EQ(debug.hide().code(), ErrorCode::WrongPhase);
}

TEST(FrameworkNames, OnlyAFeatureDeclaresThem)
{
	ParameterIds ids;
	ParamSetDescriptor params(ids);
	params.addDouble("ofxgrip_about");
	EXPECT_EQ(params.find("ofxgrip_about"), nullptr);
	EXPECT_EQ(params.finish().code(), ErrorCode::InvalidParameter);
}

TEST(ManifestEffectEnd, FeaturesEndInReverseWhateverTheObserversDo)
{
	std::vector<std::string> order;
	ManifestRig rig(menuManifest(), [&](ExtensionSystem& system) {
		system.load(std::make_unique<EventProbe>("late", EventId::DestroyInstance, 20, [&](Event&) { order.emplace_back("late"); throw std::runtime_error("late"); }));
		system.load(std::make_unique<EventProbe>("early", EventId::DestroyInstance, -30, [&](Event&) { order.emplace_back("early"); }));
	});
	rig.instance.reset();
	EXPECT_EQ(order, (std::vector<std::string>{"late", "early"}));
}
