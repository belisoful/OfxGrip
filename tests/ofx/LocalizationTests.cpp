// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The localization of a native effect and of a manifest-based one, through the mini host.
#include <ofxgrip/core/I18n.hpp>
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/ofx/features/Localization.hpp>
#include <ofxgrip/ofx/features/Visibility.hpp>

#include "../TestEnvironment.hpp"
#include "FeatureRig.hpp"

#include <filesystem>
#include <fstream>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

const char* kStrings = R"("Gain" = "Pegel";
"Per-channel gains" = "Kanalweise";
"Soft" = "Weich";
"Hard" = "Hart";
hello = "Hallo \"Welt\"\n";
"About" = "Info";
"Source" = "Quelle";
)";

StringTable sampleTable()
{
	StringTable table;
	EXPECT_TRUE(StringTable::parseStrings(kStrings, table).ok());
	return table;
}

Localization::Switches allOff()
{
	Localization::Switches off;
	off.localizeNames = off.localizeValues = off.localizeMenus = off.delocalizeNames = off.delocalizeValues = off.delocalizeMenus = false;
	return off;
}

StringParam gText;
ChoiceParam gMode;
DoubleParam gGain;
std::vector<std::string> gSeen;

/*! Reads the text while the instance is created and after a change of `softness`, and writes keys
    when `gain` changes. */
class Reads final : public Component {
public:
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override
	{
		ParamSet& params = effect.params();
		if (change.name == "softness") {
			gSeen.push_back(params.get(gText));
		} else if (change.name == "gain") {
			EXPECT_FALSE(params.set(gText, "Hard"));
			EXPECT_FALSE(params.set(gMode, 0));
			EXPECT_FALSE(params.setLabel(gGain, "Soft"));
			EXPECT_FALSE(params.setOptions(gMode, {{"Hard", "", std::nullopt}, {"Soft", "", std::nullopt}}));
		}
		return Error::none();
	}
	Error created(ImageEffect& effect) override
	{
		gSeen.push_back(effect.params().get(gText));
		return Error::none();
	}
};

NativeRig::Describe localizedWith(std::function<void(ContextDescriptor&)> add)
{
	return [add = std::move(add)](ContextDescriptor& context) {
		gGain = context.params().addDouble("gain").label("Gain").hint("hello").defaultValue(1).range(0, 2);
		gMode = context.params().addChoice("mode").label("Per-channel gains").option("Soft").option("Hard").defaultIndex(1);
		gText = context.params().addString("text").label("Text").defaultValue("Soft");
		context.params().addDouble("softness").defaultValue(1).range(0, 2);
		context.add<Visibility>(std::vector<VisibilityRule>{{"softness", "mode == 'Soft'", ""}});
		context.add<Reads>();
		add(context);
	};
}

std::string stringProp(minihost::Param* param, const char* property)
{
	return param->props().getString(property);
}

/*! A bundle folder with a German table. */
std::filesystem::path bundleWithTable()
{
	const std::filesystem::path bundle = std::filesystem::temp_directory_path() / ("ofxgrip-localization-" + currentTestTag()) / "Test.ofx.bundle";
	const std::filesystem::path folder = bundle / "Contents" / "Resources" / "de.lproj";
	std::error_code ec;
	std::filesystem::create_directories(folder, ec);
	std::ofstream(folder / "Localizable.strings") << kStrings;
	return bundle;
}

}  // namespace

TEST(LocalizationFeature, RewritesTheTextOfAManifest)
{
	const StringTable table = sampleTable();
	EffectManifest m;
	m.identity.ofxId = "com.test.i18n";
	m.identity.name = "Gain";
	m.identity.shortName = "Gain";
	m.identity.description = "hello";
	m.identity.grouping = "About";
	m.parameters.push_back(ParameterSpec::floatParam(1, "gain", "Gain", 1, 0, 2).withHint("hello").withHost("nuke", HostOverride{false, std::string("Gain")}));
	m.parameters.push_back(ParameterSpec::menuParam(2, "mode", "Per-channel gains", {{"soft", "Soft"}, {"hard", ""}}, 0));
	m.parameters.push_back(ParameterSpec::stringParam(3, "label", "About", "Soft"));
	m.parameters.push_back(ParameterSpec::groupParam(4, "group", "Gain", {ParameterSpec::boolParam(5, "inner", "Soft", true)}));
	m.about.name = "About";
	m.about.mainText = "hello";
	AboutEntry link;
	link.label = "Soft";
	link.url = "https://example.com";
	m.about.entries.push_back(link);
	AboutEntry dialog;
	dialog.kind = AboutEntry::Kind::Dialog;
	dialog.label = "Hard";
	dialog.dialogText = "Gain";
	m.about.entries.push_back(dialog);
	ManifestPreset preset;
	preset.name = "Soft";
	m.presets.push_back(preset);
	localizeManifest(m, table);
	EXPECT_EQ(m.identity.name, "Pegel");
	EXPECT_EQ(m.identity.description, "Hallo \"Welt\"\n");
	EXPECT_EQ(m.identity.grouping, "Info");
	EXPECT_EQ(m.parameters[0].label, "Pegel");
	EXPECT_EQ(m.parameters[0].hint, "Hallo \"Welt\"\n");
	EXPECT_EQ(*m.parameters[0].hosts.at("nuke").label, "Pegel");
	EXPECT_EQ(m.parameters[1].label, "Kanalweise");
	EXPECT_EQ(m.parameters[1].options[0].label, "Weich");
	EXPECT_EQ(m.parameters[1].options[1].label, "hard");
	EXPECT_EQ(m.parameters[2].defaultValue, Value("Weich"));
	EXPECT_EQ(m.parameters[3].children[0].label, "Weich");
	EXPECT_EQ(m.about.name, "Info");
	EXPECT_EQ(m.about.entries[0].label, "Weich");
	EXPECT_EQ(m.about.entries[1].dialogText, "Pegel");
	EXPECT_EQ(m.presets[0].name, "Weich");
}

TEST(LocalizationFeature, TheHostGetsTheDisplayStringsAndTheEffectKeepsTheKeys)
{
	gSeen.clear();
	NativeRig rig(localizedWith([](ContextDescriptor& context) { context.add<Localization>(sampleTable()); }));
	const minihost::ParamSet* described = rig.host.contextParams(kOfxImageEffectContextFilter);
	EXPECT_EQ(stringProp(described->find("gain"), kOfxPropLabel), "Pegel");
	EXPECT_EQ(stringProp(described->find("gain"), kOfxParamPropHint), "Hallo \"Welt\" ");
	EXPECT_EQ(described->find("mode")->props().getStrings(kOfxParamPropChoiceOption), (std::vector<std::string>{"Weich", "Hart"}));
	EXPECT_EQ(stringProp(described->find("text"), kOfxPropLabel), "Text");
	EXPECT_EQ(stringProp(described->find("text"), kOfxParamPropDefault), "Weich");
	// The instance reads keys, from its creation on, and a rule names an option by its key.
	EXPECT_EQ(gSeen, std::vector<std::string>{"Soft"});
	ParamSet& params = rig.effect().params();
	EXPECT_EQ(params.declaration(gMode.id)->options[0].label, "Soft");
	EXPECT_TRUE(rig.secret("softness"));
	rig.edit("mode", 0);
	EXPECT_FALSE(rig.secret("softness"));
}

TEST(LocalizationFeature, ANativeEffectWritesKeysAndTheHostStoresDisplayStrings)
{
	gSeen.clear();
	NativeRig rig(localizedWith([](ContextDescriptor& context) { context.add<Localization>(sampleTable()); }));
	ASSERT_EQ(rig.edit("gain", 2), kOfxStatOK);
	EXPECT_EQ(minihost::stringValue(*rig.instance, "text"), "Hart");
	EXPECT_EQ(rig.value("mode"), 0);
	EXPECT_EQ(stringProp(rig.instance->param("gain"), kOfxPropLabel), "Weich");
	EXPECT_EQ(rig.instance->param("mode")->props().getStrings(kOfxParamPropChoiceOption), (std::vector<std::string>{"Hart", "Weich"}));
	rig.edit("softness", 0);
	EXPECT_EQ(gSeen, (std::vector<std::string>{"Soft", "Hard"}));
}

TEST(LocalizationFeature, ASwitchThatIsOffLeavesItsTextAlone)
{
	NativeRig rig(localizedWith([](ContextDescriptor& context) { context.add<Localization>(sampleTable(), allOff()); }));
	const minihost::ParamSet* described = rig.host.contextParams(kOfxImageEffectContextFilter);
	EXPECT_EQ(stringProp(described->find("gain"), kOfxPropLabel), "Gain");
	EXPECT_EQ(described->find("mode")->props().getStrings(kOfxParamPropChoiceOption)[0], "Soft");
	EXPECT_EQ(stringProp(described->find("text"), kOfxParamPropDefault), "Soft");
	Localization localization(sampleTable(), allOff());
	Value value("Weich");
	localization.delocalizeValue(value);
	EXPECT_EQ(value, Value("Weich"));
}

TEST(LocalizationFeature, ReadsTheTableOfTheBundle)
{
	const std::filesystem::path bundle = bundleWithTable();
	setTestEnv("OFXGRIP_LANGUAGE", "de");
	EffectDescriptor effect;
	effect.bundlePath = pathText(bundle);
	effect.label = "Gain";
	effect.grouping = "About";
	effect.description = "unknown";
	Localization::localize(effect);
	EXPECT_EQ(effect.label, "Pegel");
	EXPECT_EQ(effect.grouping, "Info");
	EXPECT_EQ(effect.description, "unknown");
	EXPECT_TRUE(effect.shortLabel.empty());
	const HostProfile profile;
	ParameterIds ids;
	ContextDescriptor context(EffectKind::Filter, profile, ids, pathText(bundle));
	context.params().addDouble("Gain");
	const Localization& found = context.add<Localization>();
	EXPECT_EQ(found.table().size(), 7u);
	ContextDescriptor elsewhere(EffectKind::Filter, profile, ids, "/tmp/ofxgrip-no-such.ofx.bundle");
	EXPECT_TRUE(elsewhere.add<Localization>().table().empty());
	unsetTestEnv("OFXGRIP_LANGUAGE");
	ASSERT_FALSE(context.finish());
	context.prepareForHost();
	// A parameter and a clip without a label show their names.
	EXPECT_EQ(context.params().find("Gain")->label, "Pegel");
	EXPECT_EQ(context.clips().front().label, "Quelle");
}
