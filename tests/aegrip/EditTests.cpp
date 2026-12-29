// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// What an edit reaches beyond the values: keyframes, menus, the playhead, the other effects, the dialogs.
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/ContentControl.hpp>
#include <ofxgrip/adapters/aegrip/SystemServices.hpp>
#include <ofxgrip/adapters/aegrip/features/Inference.hpp>
#include <ofxgrip/core/ColorPicker.hpp>

#include <algorithm>
#include <thread>

using namespace sample;

namespace {

HostTime frame(int number)
{
	return *HostTime::ofFrame(number, {24, 1});
}

/*! Runs work at a click on the button. */
Rig rigAt(std::function<void(const Probe&, ParamChange&)> work, mini::HostOptions options = mini::HostOptions::spec())
{
	return Rig(
		[work](Probe& probe) {
			probe.change = [work](const Probe& effect, ParamChange& change) {
				if (change.is(effect.reset)) {
					work(effect, change);
				}
				return Error::none();
			};
		},
		std::move(options));
}

void click(Rig& rig)
{
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
}

/*! Takes the place of the system's color dialog while it lives. */
class Picker {
public:
	explicit Picker(ofxgrip::ColorPicker picker) { ofxgrip::setColorPicker(std::move(picker)); }
	~Picker() { ofxgrip::setColorPicker({}); }
	Picker(const Picker&) = delete;
	Picker& operator=(const Picker&) = delete;
};

/*! Notes what a control hands its content. */
class Heard final : public ViewContent {
public:
	explicit Heard(std::vector<std::string>& events) : events_(events) {}
	void draw(DrawKit&) override {}
	void mouseDown(const ViewMouse& event) override { note("down", event); }
	void mouseDragged(const ViewMouse& event) override { note("drag", event); }
	void mouseUp(const ViewMouse& event) override { note("up", event); }

private:
	void note(const std::string& what, const ViewMouse& event) { events_.push_back(what + " " + std::to_string(static_cast<int>(event.position.x))); }
	std::vector<std::string>& events_;
};

}  // namespace

TEST(AegripEdit, KeyframesAreReplacedAndChangedInOneStepEach)
{
	int round = 0;
	Rig rig = rigAt([&round](const Probe& effect, ParamChange& change) {
		switch (round++) {
		case 0:
			EXPECT_TRUE(change.setKeys(effect.radius, {{frame(2), 1.0}, {frame(10), 5.0}}).ok());
			EXPECT_EQ(change.keyTimes(effect.radius.id).value(), (std::vector<HostTime>{frame(2), frame(10)}));
			break;
		case 1:
			EXPECT_TRUE(change.editKeys(effect.radius.id, {.removed = {frame(2)}, .written = {{frame(10), {Value(7.0), nullptr}}, {frame(20), {Value(9.0), nullptr}}}}).ok());
			break;
		case 2:
			EXPECT_TRUE(change.setKeys(effect.center, {{frame(0), Point2D{8, 8}}}).ok());
			break;
		case 3:
			EXPECT_TRUE(change.setKeys(effect.radius, {}).ok());
			EXPECT_TRUE(change.keyTimes(effect.radius.id).value().empty());
			break;
		default:
			EXPECT_FALSE(change.editKeys(effect.gradient.id, {}).ok()) << "an arbitrary value";
			EXPECT_FALSE(change.editKeys(effect.matte.id, {}).ok()) << "a layer";
		}
	});
	click(rig);
	EXPECT_EQ(mini::numericValue(*rig.instance, "p1", 2), std::vector<double>{1});
	EXPECT_EQ(mini::numericValue(*rig.instance, "p1", 10), std::vector<double>{5});
	EXPECT_EQ(rig.instance->editNames().size(), 1u);
	click(rig);
	EXPECT_EQ(rig.instance->param("p1")->keyCount(), 2);
	EXPECT_EQ(mini::numericValue(*rig.instance, "p1", 10), std::vector<double>{7});
	EXPECT_EQ(mini::numericValue(*rig.instance, "p1", 20), std::vector<double>{9});
	EXPECT_EQ(rig.instance->editDepth(), 0);
	click(rig);
	EXPECT_EQ(mini::numericValue(*rig.instance, "p7", 0), (std::vector<double>{8, kHigh - 8})) << "y counts down for the effect";
	click(rig);
	click(rig);
}

TEST(AegripEdit, AHostThatDoesNotAnimateATypeKeepsItsValue)
{
	mini::HostOptions options = mini::HostOptions::spec();
	options.supportsBooleanAnimation = false;
	Rig rig = rigAt([](const Probe& effect, ParamChange& change) { EXPECT_EQ(change.setKeys(effect.invert, {{frame(2), true}}).code(), ErrorCode::MissingHostFeature); }, options);
	click(rig);
	EXPECT_EQ(rig.instance->param("p5")->keyCount(), 0);
}

TEST(AegripEdit, AMenuShowsOtherEntriesWhereTheHostTakesThem)
{
	const auto labels = [](const Rig& rig) { return rig.instance->param("p3")->props().getStrings(kOfxParamPropChoiceOption); };
	const auto prepare = [](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.updatesParameterUI = true; };
		probe.appearance = [](const Probe& effect, ParamAppearance& params, const Instance&) {
			EXPECT_FALSE(params.setEntries(effect.mode, {}).ok());
			EXPECT_FALSE(params.setEntries(effect.mode, {{"a", "A"}, {"b", "B"}, {"c", "C"}, {"d", "D"}}).ok()) << "more than the declaration";
			static_cast<void>(params.setEntries(effect.mode, {{"soft", "Round"}, PopupEntry::separator(), {"hard", "Square"}}));
			return Error::none();
		};
	};
	{
		Rig rig(prepare);
		EXPECT_EQ(labels(rig), (std::vector<std::string>{"Round", "Square"}));
	}
	Rig fixed(prepare, mini::HostOptions::resolve21());
	EXPECT_EQ(labels(fixed), (std::vector<std::string>{"Soft", "Hard"}));
}

TEST(AegripEdit, AClickMovesThePlayheadAndFindsTheOtherEffects)
{
	std::vector<HostTime> starts;
	Rig rig = rigAt([&starts](const Probe&, ParamChange& change) {
		EXPECT_TRUE(change.movePlayhead(frame(12)).ok());
		starts = change.effectStarts().value();
	});
	click(rig);
	EXPECT_EQ(rig.instance->currentTime(), 12);
	EXPECT_EQ(starts, std::vector<HostTime>{frame(0)});
	mini::Project later = rig.project;
	later.firstFrame = 7;
	const std::unique_ptr<mini::Instance> other = rig.host.createInstance(kOfxImageEffectContextFilter, later);
	ASSERT_NE(other, nullptr);
	ASSERT_EQ(other->instanceChanged("p12"), kOfxStatOK);
	EXPECT_EQ(starts, (std::vector<HostTime>{frame(0), frame(7)}));
}

TEST(AegripEdit, AColorDialogHoldsNoLockAndGivesTheUsersColor)
{
	Rig* open = nullptr;
	std::string title;
	const Picker picker([&](const std::string& shown, const RGB& start) -> ofxgrip::Result<std::optional<RGB>> {
		title = shown;
		// The host renders while the dialog is open.
		std::thread([&] { EXPECT_TRUE(open->instance->render({}).ok()); }).join();
		return start.r > 0.9 ? std::optional<RGB>(RGB{0, 0.25, 0.5}) : std::nullopt;
	});
	Rig rig = rigAt([](const Probe& effect, ParamChange& change) {
		const Result<std::optional<RGB>> picked = change.pickColor("Tint", change.value(effect.tint));
		ASSERT_TRUE(picked.ok()) << picked.error().describe();
		if (picked.value()) {
			EXPECT_TRUE(change.set(effect.tint, *picked.value()).ok());
		}
	});
	open = &rig;
	click(rig);
	EXPECT_EQ(title, "Tint");
	EXPECT_EQ(mini::numericValue(*rig.instance, "p4"), (std::vector<double>{0, 0.25, 0.5}));
	click(rig);
	EXPECT_EQ(mini::numericValue(*rig.instance, "p4"), (std::vector<double>{0, 0.25, 0.5})) << "the user cancelled";
}

TEST(AegripEdit, TheOptionsButtonHasItsNameAndShowsAMessage)
{
	Rig rig([](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) {
			descriptor.optionsDialog = true;
			descriptor.optionsName = "Check Out...";
		};
		probe.dialog = [](Instance&, std::string& message) {
			message = "All is well.";
			return Error::none();
		};
	});
	EXPECT_EQ(rig.instance->param("options")->props().getString(kOfxPropLabel), "Check Out...");
	ASSERT_EQ(rig.instance->instanceChanged("options"), kOfxStatOK);
	const std::vector<std::string> messages = rig.instance->messages();
	EXPECT_TRUE(std::any_of(messages.begin(), messages.end(), [](const std::string& text) { return text.find("All is well.") != std::string::npos; }));
	std::vector<Error> problems;
	EXPECT_EQ(EffectDeclaration::make(plainMaker([](EffectDescriptor& descriptor) { descriptor.optionsName = "Options"; }), problems), nullptr) << "a name for no button";
}

namespace {

/*! Changes with time while its checkbox is on. */
class Flicker final : public Effect {
public:
	CheckboxParam moves;
	FloatSliderParam speed;
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Flicker";
		descriptor.matchName = "com.example.flicker";
		descriptor.category = "Samples";
		descriptor.variesOverTime = true;
		descriptor.dynamicFlags = true;
	}
	void declareParams(ParamDeclarations& params) override
	{
		moves = params.checkbox(1, "Moves").defaultValue(true);
		speed = params.floatSlider(2, "Speed").range(0, 10).defaultValue(1);
	}
	Error dynamicFlags(const ParamReader& params, DynamicFlags& flags) const override
	{
		EXPECT_TRUE(flags.variesOverTime) << "the descriptor's answer";
		flags.variesOverTime = params.value(moves);
		return Error::none();
	}
};

}  // namespace

TEST(AegripEdit, AnEffectTellsForItsParametersWhetherTimeChangesIt)
{
	EffectRig rig([] { return std::make_unique<Flicker>(); });
	const std::vector<std::string> asks = rig.host.descriptorProps()->getStrings(kOfxImageEffectPropClipPreferencesSlaveParam);
	EXPECT_EQ(asks, (std::vector<std::string>{"p1", "p2"}));
	const auto varies = [&] {
		EXPECT_EQ(rig.instance->clipPreferences(), kOfxStatOK);
		return rig.instance->frameVarying();
	};
	EXPECT_TRUE(varies());
	rig.instance->setParam("p1", {0});
	EXPECT_FALSE(varies());
	rig.instance->setParam("p2", {4}, 5, true);
	EXPECT_TRUE(varies()) << "a parameter with keyframes has several values";
}

TEST(AegripEdit, ACacheKeyOfAGripNeedsItsStatement)
{
	const auto stated = std::make_shared<bool>(true);
	const auto wrote = std::make_shared<int>(0);
	const auto maker = [=](Probe& probe) {
		probe.describe = [stated](EffectDescriptor& descriptor) { descriptor.mixesDependencies = *stated; };
		probe.pre = [wrote](const Everything&, PreRender& pre) {
			pre.dependsOn([&](ByteWriter& writer) {
				writer.str("a font");
				++*wrote;
			});
			EXPECT_FALSE(pre.background().has_value()) << "OpenFX has no composition";
			const PassthroughInferenceBackend model;
			Inference::request(pre, Effect::kInput, model);
			return Error::none();
		};
	};
	{
		Rig rig(maker);
		EXPECT_TRUE(rig.instance->render({}).ok());
		EXPECT_GT(*wrote, 0);
	}
	*stated = false;
	*wrote = 0;
	Rig rig(maker);
	EXPECT_FALSE(rig.instance->render({}).ok());
	EXPECT_EQ(*wrote, 0);
}

TEST(AegripEdit, TheLastStepOfADragReachesTheContent)
{
	std::vector<std::string> events;
	Rig rig([&events](Probe& probe) {
		probe.control = [&events](const Everything& effect, ParameterId id, UiParameters& params) -> std::unique_ptr<EffectControl> {
			return id == effect.gradient.id ? std::make_unique<ContentControl>(params, std::make_shared<Heard>(events)) : nullptr;
		};
	});
	rig.instance->setParam("p11control", {1});
	ASSERT_EQ(rig.instance->overlayDraw(), kOfxStatOK);
	// The panel lies eight pixels inside the layer's lower left corner.
	rig.instance->overlayPenDown({18, 18});
	rig.instance->overlayPenMotion({22, 18});
	rig.instance->overlayPenUp({28, 18});
	EXPECT_EQ(events, (std::vector<std::string>{"down 10", "drag 14", "drag 20", "up 20"}));
	events.clear();
	rig.instance->overlayPenDown({18, 18});
	rig.instance->overlayPenMotion({28, 18});
	rig.instance->overlayPenUp({28, 18});
	EXPECT_EQ(events, (std::vector<std::string>{"down 10", "drag 20", "up 20"})) << "a place the control has heard of comes once";
}

TEST(AegripEdit, AnEffectFindsItsHostAndItsBundle)
{
	const ofxgrip::HostProfile native = fullHost();
	const HostProfile profile(native);
	EXPECT_EQ(profile.app(), HostApp::Unknown);
	EXPECT_EQ(toString(profile.app()), "OpenFX");
	EXPECT_FALSE(profile.supports(Capability::CompositionScene));
	EXPECT_FALSE(profile.supports(Capability::ClipInfo));
	EXPECT_TRUE(profile.supports(Capability::SharedEffectData));
	static const char here = 0;
	EXPECT_NE(pluginFileOf(&here).string().find("ofxgrip_aegrip_tests"), std::string::npos);
	EXPECT_TRUE(pluginFileOf(nullptr).empty());
	EXPECT_EQ(resourceBundleOf("/Plugins/Glow.ofx.bundle/Contents/MacOS/Glow.ofx"), "/Plugins/Glow.ofx.bundle");
	EXPECT_EQ(resourceBundleOf("/Plugins/Glow.ofx"), "/Plugins/Glow.ofx");
}

TEST(AegripEdit, ACursorIsAskedForNowhereAndStillAnswers)
{
	const Declared made = declare();
	TableHost host;
	class Held final : public ControlHost {
	public:
		explicit Held(TableHost& table) : table_(table) {}
		ParamHost& params() override { return table_; }
		const Instance& instance() override { return own_; }
		Instance& editInstance() override { return own_; }

	private:
		TableHost& table_;
		Instance own_{Instance::create(nullptr)};
	} held(host);
	UiParameters params(made.declaration->params(), held, ControlPanel::Layer);
	EffectControl control(params);
	OverlayGeometry geometry;
	geometry.imageBounds = {0, 0, 100, 100};
	EXPECT_EQ(control.cursor({5, 5}, {}, geometry), Cursor::Host);
	EXPECT_FALSE(params.pickColor("Color", {}).ok()) << "outside the user's event";
}

TEST(AegripPath, TheUserDrawsAPathThatTheRenderReads)
{
	PathParam path;
	int told = 0;
	PathData drawn;
	const auto prepare = [&](Probe& probe) {
		probe.more = [&](ParamDeclarations& params) { path = params.path(90, "Shape").notifies(); };
		probe.change = [&](const Probe&, ParamChange& change) {
			told += change.is(path) ? 1 : 0;
			return Error::none();
		};
		probe.work = [&](const Probe&, const RenderFrame& frame) {
			drawn = frame.path(path);
			return frame.copy(Effect::kInput);
		};
	};
	Rig rig(prepare);
	ASSERT_NE(rig.instance->param("p90"), nullptr);
	EXPECT_TRUE(rig.flag("p90", kOfxParamPropSecret, 0));
	EXPECT_FALSE(rig.flag("p90control", kOfxParamPropSecret, 0));
	EXPECT_TRUE(rig.instance->render({}).ok());
	EXPECT_TRUE(drawn.empty());

	EXPECT_EQ(rig.instance->overlayDraw(), kOfxStatOK);
	static_cast<void>(rig.instance->overlayPenDown({10, 28}));
	rig.instance->overlayPenUp({10, 28});
	EXPECT_EQ(told, 0) << "the path is shown on request alone";
	rig.instance->setParam("p90control", {1});
	for (const Point2D& corner : {Point2D{8, 4}, {40, 4}, {40, 28}, {8, 4}}) {
		EXPECT_EQ(rig.instance->overlayPenDown(corner), kOfxStatOK);
		rig.instance->overlayPenUp(corner);
	}
	EXPECT_EQ(told, 4);
	EXPECT_TRUE(rig.instance->render({}).ok());
	ASSERT_EQ(drawn.vertices().size(), 3u);
	EXPECT_TRUE(drawn.closed());
	EXPECT_EQ(drawn.vertices()[0].location, (Point2D{8, kHigh - 4.0})) << "a frame counts from its top";
	EXPECT_EQ(drawn.vertices()[2].location, (Point2D{40, kHigh - 28.0}));

	mini::RenderRequest half;
	half.renderScale = {0.5, 0.5};
	rig.instance->setInput("Source", ofxgrip::testing::flat({0, 0, 0, 1}, ofxgrip::Components::RGBA, {0, 0, kWide / 2, kHigh / 2}));
	EXPECT_TRUE(rig.instance->render(half).ok());
	EXPECT_EQ(drawn.vertices()[2].location, (Point2D{20, (kHigh - 28) / 2.0})) << "the pixels of a smaller render";

	rig.reopen();
	EXPECT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(drawn.vertices().size(), 3u) << "the project keeps it";
}

TEST(AegripPath, ATangentTurnsOverWithItsVertex)
{
	PathParam path;
	PathData drawn;
	Rig rig([&](Probe& probe) {
		probe.more = [&](ParamDeclarations& params) { path = params.path(90, "Shape"); };
		probe.work = [&](const Probe&, const RenderFrame& frame) {
			drawn = frame.path(path);
			return frame.copy(Effect::kInput);
		};
	});
	const std::vector<PathVertex> vertices{{{8, 4}, {-2, 1}, {2, 3}, 0, PathStyle::Bezier}, {{40, 4}, {0, 0}, {0, 0}, 0, PathStyle::Linear}};
	rig.instance->setStringParam("p90", PathData(vertices, false).toText());
	EXPECT_TRUE(rig.instance->render({}).ok());
	ASSERT_EQ(drawn.vertices().size(), 2u);
	EXPECT_EQ(drawn.vertices()[0].inTangent, (Point2D{-2, -1}));
	EXPECT_EQ(drawn.vertices()[0].outTangent, (Point2D{2, -3}));
	rig.instance->setStringParam("p90", "no path");
	EXPECT_TRUE(rig.instance->render({}).ok());
	EXPECT_TRUE(drawn.empty());
}
