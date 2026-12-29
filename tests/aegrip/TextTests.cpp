// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Text and font parameters, declarations as AEGrip's sources write them, and the names an effect uses.
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/RowContent.hpp>
#include <ofxgrip/adapters/aegrip/ValueControls.hpp>
#include <ofxgrip/adapters/aegrip/features/FontMenu.hpp>
#include <ofxgrip/adapters/aegrip/features/InstanceTracker.hpp>
#include <ofxgrip/adapters/aegrip/features/Licensing.hpp>
#include <ofxgrip/adapters/aegrip/features/Localization.hpp>
#include <ofxgrip/adapters/aegrip/features/SimulationBake.hpp>

using namespace sample;

namespace {

TextParam textIn(ParamDeclarations& params)
{
	return params.arbitrary<TextValue>(1, "Text").defaultValue(TextValue{"Title"}).control(static_cast<int>(kTextRow.width), static_cast<int>(kTextRow.height));
}

/*! An effect with a menu of the given families. */
EffectMaker fontMaker(const std::vector<std::string>& families)
{
	auto menu = std::make_shared<FontMenu*>(nullptr);
	return plainMaker([=](EffectDescriptor& descriptor) { *menu = &descriptor.add<FontMenu>(FontMenuSpec{.id = 1, .familyId = 2, .family = "Beta", .families = families}); },
	                  [=](ParamDeclarations& params) { (*menu)->declare(params); });
}

}  // namespace

TEST(AegripText, ATextIsTheHostsOwnTextField)
{
	auto seen = std::make_shared<std::string>();
	auto text = std::make_shared<TextParam>();
	EffectRig rig(plainMaker({}, [text](ParamDeclarations& params) { *text = textIn(params); },
	                         [=](const RenderFrame& frame) {
		                         *seen = frame.value(*text).text;
		                         return frame.copy(Effect::kInput);
	                         }));
	ASSERT_NE(rig.instance->param("p1"), nullptr);
	EXPECT_EQ(rig.instance->param("p1")->type(), kOfxParamTypeString);
	EXPECT_FALSE(rig.flag("p1", kOfxParamPropSecret, 0));
	EXPECT_EQ(rig.instance->param("p1")->props().getString(kOfxParamPropStringMode), kOfxParamStringIsSingleLine);
	EXPECT_EQ(rig.instance->param("p1control"), nullptr) << "no switch for a control that is not made";
	EXPECT_FALSE(rig.instance->hasOverlay());
	EXPECT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(*seen, "Title");
	rig.instance->setStringParam("p1", "\xC3\x89t\xC3\xA9");
	rig.reopen();
	EXPECT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(*seen, "\xC3\x89t\xC3\xA9");
}

TEST(AegripText, ATextOfSeveralLinesGetsAFieldOfSeveralLines)
{
	EffectRig rig(plainMaker({}, [](ParamDeclarations& params) {
		params.arbitrary<TextValue>(1, "Stated").multiline();
		params.arbitrary<TextValue>(2, "Default").defaultValue(TextValue{"one\ntwo"});
		params.arbitrary<TextValue>(3, "Control").control(200, 60);
		params.arbitrary<TextValue>(4, "Line");
	}));
	for (const char* name : {"p1", "p2", "p3"}) {
		EXPECT_EQ(rig.instance->param(name)->props().getString(kOfxParamPropStringMode), kOfxParamStringIsMultiLine) << name;
	}
	EXPECT_EQ(rig.instance->param("p4")->props().getString(kOfxParamPropStringMode), kOfxParamStringIsSingleLine);
}

TEST(AegripText, AChangeWritesAndHidesAText)
{
	Rig rig([](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.updatesParameterUI = true; };
		probe.more = [](ParamDeclarations& params) { params.arbitrary<TextValue>(30, "Title"); };
		probe.change = [](const Probe&, ParamChange& change) { return change.set(TextParam{30}, TextValue{"written"}); };
		probe.appearance = [](const Probe&, ParamAppearance& params, const Instance&) { return params.setHidden(TextParam{30}, params.value(TextParam{30}).text == "written"); };
	});
	EXPECT_FALSE(rig.flag("p30", kOfxParamPropSecret, 0));
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_EQ(mini::stringValue(*rig.instance, "p30"), "written");
	EXPECT_TRUE(rig.flag("p30", kOfxParamPropSecret, 0));
}

TEST(AegripText, ATextRowShowsTheTextAndEditsNothing)
{
	class Host final : public ControlHost {
	public:
		ParamHost& params() override { return table; }
		const Instance& instance() override { return own; }
		Instance& editInstance() override { return own; }
		TableHost table;
		Instance own{Instance::create(nullptr)};
	};
	auto text = std::make_shared<TextParam>();
	const auto declaration = plain({}, [text](ParamDeclarations& params) { *text = textIn(params); });
	Host host;
	UiParameters params(declaration->params(), host, ControlPanel::EffectControls);
	const ValueAccess<std::string> value = access(params, *text);
	EXPECT_EQ(value.read(), "Title");
	const std::unique_ptr<EffectControl> control = makeTextControl(params, "Text", false, value);
	OverlayGeometry geometry;
	geometry.imageBounds = {0, 0, kTextRow.width, kTextRow.height};
	RecordingDrawKit kit;
	control->draw(kit, geometry);
	ASSERT_EQ(kit.count("text"), 1u);
	EXPECT_EQ(std::find_if(kit.records.begin(), kit.records.end(), [](const auto& record) { return record.op == "text"; })->text, "Title");
	{
		const UiParameters::UserEvent event(params);
		control->penDown({5, 5}, {}, geometry);
		control->penUp({5, 5}, {}, geometry);
	}
	EXPECT_TRUE(host.table.values.empty());
}

TEST(AegripText, AFontMenuFollowsTheKeptNameOnAnotherMachine)
{
	const auto place = [](EffectRig& rig) { return static_cast<int>(mini::numericValue(*rig.instance, "p1").at(0)); };
	std::string kept;
	{
		EffectRig rig(fontMaker({"Alpha", "Beta", "Gamma"}));
		EXPECT_EQ(place(rig), 1) << "the default family";
		EXPECT_TRUE(rig.flag("p2", kOfxParamPropSecret, 0));
		rig.instance->setParam("p1", {2});
		ASSERT_EQ(rig.instance->instanceChanged("p1"), kOfxStatOK);
		kept = mini::stringValue(*rig.instance, "p2");
	}
	const auto openWith = [&](const std::vector<std::string>& families) {
		EffectRig rig(fontMaker(families));
		rig.open([&](mini::ParamSet& params) { params.find("p2")->setStringValue(kept); });
		return place(rig);
	};
	EXPECT_EQ(openWith({"Gamma", "Beta"}), 0) << "the menu moves to the name";
	EXPECT_EQ(openWith({"Alpha", "Beta"}), 1) << "a missing family leaves the menu";
}

TEST(AegripText, AFontMenuGivesTheRenderTheKeptName)
{
	FontMenu* menu = nullptr;
	const auto declaration = plain([&](EffectDescriptor& descriptor) { menu = &descriptor.add<FontMenu>(FontMenuSpec{.id = 1, .familyId = 2, .family = "Beta", .families = {"Alpha", "Beta"}}); },
	                               [&](ParamDeclarations& params) { menu->declare(params); });
	TableHost host;
	Instance instance = Instance::create(nullptr);
	ParamReader reader(declaration->params(), host);
	EXPECT_EQ(menu->family(reader), "Beta");
	ASSERT_FALSE(pick(*declaration, host, 1, "Alpha", instance));
	EXPECT_EQ(menu->family(reader), "Alpha");
	host.values[2] = {{}, std::make_shared<const FontFamily>(FontFamily{"Elsewhere"})};
	EXPECT_EQ(menu->family(reader), "Elsewhere") << "a family this machine lacks keeps its name";
}

TEST(AegripDeclarations, DefaultsTakeBracesAndButtonsNeedNoName)
{
	EffectRig rig(plainMaker({}, [](ParamDeclarations& params) {
		params.color(1, "Tint").defaultValue({1, 0.5, 0.25});
		params.point3D(2, "Place").defaultValue({1, 2, 3});
		params.button(3, "").label("Pick...");
		params.checkbox(4, "").label("On").defaultValue(true);
	}));
	EXPECT_EQ(mini::numericValue(*rig.instance, "p1"), (std::vector<double>{1, 0.5, 0.25}));
	EXPECT_EQ(rig.instance->param("p3")->props().getString(kOfxPropLabel), "Pick...");
	EXPECT_EQ(rig.instance->param("p4")->props().getString(kOfxPropLabel), "On");
	std::vector<Error> problems;
	EXPECT_EQ(EffectDeclaration::make(plainMaker({}, [](ParamDeclarations& params) { params.floatSlider(1, ""); }), problems), nullptr);
	EXPECT_FALSE(problems.empty());
}

TEST(AegripDeclarations, FeaturesTakeTheServicesAEGripsTake)
{
	class Folders final : public PathService {
	public:
		std::filesystem::path cacheDirectory() override { return "/cache"; }
		std::filesystem::path userSupportDirectory() override { return "/support"; }
		std::filesystem::path logDirectory() override { return "/log"; }
		std::filesystem::path channelDirectory() override { return "/channel"; }
		bool openUrl(std::string_view) override { return false; }
	};
	const auto paths = std::make_shared<Folders>();
	const auto trial = std::make_shared<TrialLicensingProvider>();
	const auto declaration = plain([&](EffectDescriptor& descriptor) {
		descriptor.add<PhysicsBake>(paths);
		descriptor.add<Licensing>(LicensingSpec{}, LicensedProduct{"com.example.product", "Product", Version{1, 0, 0}}, paths, trial, "/plugin");
	});
	ASSERT_NE(declaration, nullptr);
	EXPECT_EQ(trial->directory(), "/support");
	StringTable table;
	table.set("Radius", "Rayon");
	EXPECT_TRUE(Localization(table).table().has("Radius"));
	EXPECT_TRUE(Localization().table().entries().empty());
}

namespace names {

// The tools an effect includes are in the adapter's one namespace, qualified and not.
using namespace ofxgrip::aegrip;
static_assert(std::is_same_v<ImageBuffer, ofxgrip::aegrip::ImageBuffer> && std::is_same_v<ImageBuffer, ofxgrip::ImageBuffer>);
static_assert(std::is_same_v<ViewContent, ofxgrip::ViewContent> && std::is_same_v<ValueDictionary, ofxgrip::ValueDictionary>);
static_assert(std::is_same_v<Float4x4, ofxgrip::Float4x4> && std::is_same_v<ParticleSetup, ofxgrip::ParticleSetup>);
static_assert(std::is_same_v<HistogramChannel, ofxgrip::HistogramChannel> && std::is_same_v<ObjectTracker, ofxgrip::ObjectTracker>);
static_assert(std::is_same_v<TextStyle, ofxgrip::TextStyle> && std::is_same_v<Premultiplication, ofxgrip::Premultiplication>);
static_assert(std::is_same_v<InferenceBackend, ofxgrip::InferenceBackend> && std::is_same_v<InferenceRequest, ofxgrip::InferenceRequest>);
// A name that both have is the adapter's.
static_assert(!std::is_same_v<ofxgrip::aegrip::RenderFrame, ofxgrip::RenderFrame> && !std::is_same_v<ofxgrip::aegrip::HostProfile, ofxgrip::HostProfile>);

}  // namespace names

TEST(AegripDeclarations, AnImageTellsWhereAChannelLies)
{
	const ImageDesc desc;
	for (std::size_t c = 0; c < 4; ++c) {
		EXPECT_EQ(channelIndex(desc.channelOrder, c), c);
		EXPECT_EQ(desc.componentOf(c), c);
	}
	EXPECT_FALSE(names::preferredLanguages().empty());
}
