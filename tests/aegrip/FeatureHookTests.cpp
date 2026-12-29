// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The order of the features' hooks, and what a hook reaches in a host.
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/SystemServices.hpp>

using namespace sample;

namespace {

using Calls = std::vector<std::string>;

/*! Writes each hook's name to a list. */
struct Recorder final : EffectFeature {
	Recorder(int priority, std::string name, std::shared_ptr<Calls> log) : order(priority), label(std::move(name)), calls(std::move(log)) {}
	int priority() const noexcept override { return order; }
	Error sequenceCreated(Instance&) const override { return note("created"); }
	Error sequenceRestored(Instance&) const override { return note("restored"); }
	void sequenceDestroyed(const Instance&) const override { static_cast<void>(note("destroyed")); }
	void sequenceRenamed(const std::string& from, const Instance& instance) const override
	{
		EXPECT_NE(from, instance.id());
		static_cast<void>(note("renamed"));
	}
	Error paramChanged(ParamChange&) const override { return note("changed"); }
	Error updateParamsUI(ParamAppearance&, const Instance&) const override { return note("shown"); }
	Error note(const std::string& what) const
	{
		calls->push_back(label + " " + what);
		return refuses == what ? Error::make(ErrorCode::Failed, "The feature refused.") : Error::none();
	}
	int order;
	std::string label;
	std::shared_ptr<Calls> calls;
	std::string refuses;
};

/*! Notes every report of a control's write, and refuses the ones of one parameter. */
struct WriteGuard final : EffectFeature {
	Error controlWrites(ParameterId id, ParamWriter& params) const override
	{
		reported.push_back(id);
		if (also != kParameterIdNone && id != also) {
			// The feature's own write is no control's.
			EXPECT_TRUE(params.write(also, {Value(1.0), nullptr}).ok());
		}
		return id == refused ? Error::make(ErrorCode::Failed, "The value is locked.") : Error::none();
	}
	mutable std::vector<ParameterId> reported;
	ParameterId refused{kParameterIdNone};
	ParameterId also{kParameterIdNone};
};

class TableControl final : public ControlHost {
public:
	explicit TableControl(const EffectDeclaration& effect) : effect_(effect) {}
	ParamHost& params() override { return host; }
	const Instance& instance() override { return data; }
	Instance& editInstance() override { return data; }
	Error controlWrites(ParameterId id) override
	{
		ParamWriter writer(effect_.params(), host);
		return effect_.controlWrites(id, writer);
	}
	TableHost host;
	Instance data{Instance::create(nullptr)};

private:
	const EffectDeclaration& effect_;
};

}  // namespace

TEST(Features, RunByPriorityAroundTheEffect)
{
	const auto log = std::make_shared<Calls>();
	Rig rig([=](Probe& probe) {
		probe.describe = [=](EffectDescriptor& descriptor) {
			descriptor.updatesParameterUI = true;
			descriptor.add<Recorder>(20, "last", log);
			descriptor.add<Recorder>(-20, "first", log);
		};
		probe.sequence = [=](const std::string& what, const Instance&) { log->push_back("effect " + what); };
		probe.change = [=](const Probe&, ParamChange&) {
			log->push_back("effect changed");
			return Error::none();
		};
		probe.appearance = [=](const Probe&, ParamAppearance&, const Instance&) {
			log->push_back("effect shown");
			return Error::none();
		};
	});
	EXPECT_EQ(*log, (Calls{"first created", "last created", "effect created", "effect shown", "first shown", "last shown"}));
	log->clear();
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_EQ(*log, (Calls{"first changed", "last changed", "effect changed", "effect shown", "first shown", "last shown"}));
	log->clear();
	rig.instance.reset();
	EXPECT_EQ(*log, (Calls{"effect destroyed", "last destroyed", "first destroyed"}));
}

TEST(Features, OfOnePriorityRunInTheOrderTheyWereAdded)
{
	const auto log = std::make_shared<Calls>();
	const auto effect = plain([=](EffectDescriptor& descriptor) {
		descriptor.add<Recorder>(20, "one", log);
		descriptor.add<Recorder>(20, "two", log);
	});
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	EXPECT_EQ(*log, (Calls{"one created", "two created"}));
}

TEST(Features, AnErrorKeepsTheChangeFromTheRest)
{
	const auto log = std::make_shared<Calls>();
	const auto effect = plain([=](EffectDescriptor& descriptor) {
		descriptor.add<Recorder>(1, "one", log).refuses = "changed";
		descriptor.add<Recorder>(2, "two", log);
	}, [](ParamDeclarations& params) { params.button(1, "Go"); });
	TableHost host;
	EXPECT_TRUE(change(*effect, host, 1));
	EXPECT_EQ(*log, Calls{"one changed"});
}

TEST(Features, DeclareParametersAndEditTheEffects)
{
	struct Declaring final : EffectFeature {
		void declareParams(ParamDeclarations& params) override { params.floatSlider(9991, "Own"); }
		void paramsDeclared(ParamDeclarations& params) override
		{
			for (ParamSpec& spec : params.specs()) {
				spec.name += "!";
			}
		}
	};
	const auto effect = plain([](EffectDescriptor& descriptor) { descriptor.add<Declaring>(); }, [](ParamDeclarations& params) { params.floatSlider(1, "Amount"); });
	EXPECT_EQ(effect->params().find(1)->name, "Amount!");
	EXPECT_EQ(effect->params().find(9991)->name, "Own!");
}

TEST(Features, AReplacedValueReachesTheEffectAndTheMarkTheOutput)
{
	struct Doubling final : EffectFeature {
		Error prepare(PreRender& pre) const override
		{
			pre.replaceValue(1, {Value(pre.valueAt(1, pre.info().time).value.toDouble() * 2), nullptr});
			return Error::none();
		}
		std::optional<WatermarkConfiguration> watermark(const RenderSnapshot& snapshot) const override
		{
			WatermarkConfiguration mark = WatermarkConfiguration::trial("Mark");
			mark.fontSize = 400;  // In a frame 1080 pixels high.
			return snapshot.valueOf(1).value.toDouble() > 50 ? std::optional(mark) : std::nullopt;
		}
	};
	auto radius = std::make_shared<double>();
	Rig rig([=](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.add<Doubling>(); };
		probe.work = [=](const Probe& effect, const RenderFrame& frame) {
			*radius = frame.value(effect.radius);
			return frame.copy(Effect::kInput);
		};
	});
	const auto distinct = [](const mini::RenderResult& result) {
		int changed = 0;
		for (int y = 0; y < kHigh; ++y) {
			for (int x = 0; x < kWide; ++x) {
				changed += std::abs(ofxgrip::readComponent(result.image.view().pixel(x, y), result.image.desc().depth, 1) - 0.25f) > 1e-4f ? 1 : 0;
			}
		}
		return changed;
	};
	const mini::RenderResult plainFrame = rig.instance->render({});
	ASSERT_TRUE(plainFrame.ok());
	EXPECT_EQ(*radius, 20);
	EXPECT_EQ(distinct(plainFrame), 0);
	rig.instance->setParam("p1", {30});
	const mini::RenderResult marked = rig.instance->render({});
	ASSERT_TRUE(marked.ok());
	EXPECT_GT(distinct(marked), 0);
}

TEST(Features, ADuplicatesFirstChangeRenamesItOnce)
{
	const auto log = std::make_shared<Calls>();
	Rig rig([=](Probe& probe) {
		probe.describe = [=](EffectDescriptor& descriptor) { descriptor.add<Recorder>(0, "feature", log); };
	});
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_EQ(std::count(log->begin(), log->end(), "feature renamed"), 0) << "a new effect has its own identifier";
	rig.reopen();
	log->clear();
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_EQ(*log, (Calls{"feature renamed", "feature changed", "feature changed"}));
}

TEST(ControlWrites, AreReportedOncePerEventAndParameter)
{
	WriteGuard* guard = nullptr;
	const auto effect = plain([&](EffectDescriptor& descriptor) { guard = &descriptor.add<WriteGuard>(); },
		[](ParamDeclarations& params) {
			params.floatSlider(1, "One");
			params.floatSlider(2, "Two");
			params.floatSlider(3, "Three");
		});
	guard->refused = 2;
	guard->also = 3;
	TableControl control(*effect);
	UiParameters params(effect->params(), control, ControlPanel::Composition);
	{
		const UiParameters::UserEvent event(params);
		{
			const UiParameters::UserEvent nested(params);
			EXPECT_TRUE(params.set(FloatSliderParam{1}, 5).ok());
		}
		EXPECT_TRUE(params.isWritable());
		EXPECT_TRUE(params.set(FloatSliderParam{1}, 6).ok());
		EXPECT_FALSE(params.set(FloatSliderParam{2}, 6).ok());
	}
	EXPECT_FALSE(params.isWritable());
	EXPECT_EQ(guard->reported, (std::vector<ParameterId>{1, 2}));
	EXPECT_EQ(control.host.values.at(1).value.toDouble(), 6);
	EXPECT_EQ(control.host.values.count(2), 0U);
	EXPECT_EQ(control.host.values.at(3).value.toDouble(), 1);
	{
		const UiParameters::UserEvent event(params);
		EXPECT_TRUE(params.set(FloatSliderParam{1}, 7).ok());
	}
	EXPECT_EQ(guard->reported.size(), 3U) << "each event reports";
}

TEST(ControlWrites, AHandleOfAPointIsAControl)
{
	auto guard = std::make_shared<WriteGuard*>(nullptr);
	Rig rig([=](Probe& probe) {
		probe.describe = [=](EffectDescriptor& descriptor) { *guard = &descriptor.add<WriteGuard>(); };
	});
	const auto drag = [&](Point2D to) {
		rig.instance->overlayPenDown({ofxgrip::minihost::numericValue(*rig.instance, "p7")[0], ofxgrip::minihost::numericValue(*rig.instance, "p7")[1]});
		rig.instance->overlayPenMotion(to);
		rig.instance->overlayPenUp(to);
	};
	drag({20, 10});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p7"), (std::vector<double>{20, 10}));
	ASSERT_FALSE((*guard)->reported.empty());
	EXPECT_EQ((*guard)->reported.front(), 7U);
	(*guard)->refused = 7;
	drag({40, 10});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p7"), (std::vector<double>{20, 10}));
}

TEST(PointHandles, ADragOfAPointThatNotifiesReachesTheEffect)
{
	std::vector<std::pair<ParameterId, Point2D>> heard;
	Rig rig([&](Probe& probe) {
		probe.more = [](ParamDeclarations& params) { params.point(90, "Pin").notifies(); };
		probe.change = [&](const Probe&, ParamChange& change) {
			heard.emplace_back(change.changed(), change.value(PointParam{90}));
			return Error::none();
		};
	});
	const std::vector<double> before = ofxgrip::minihost::numericValue(*rig.instance, "p90");
	rig.instance->setParam("p7", {2, 2});
	rig.instance->overlayPenDown({before[0], before[1]});
	rig.instance->overlayPenMotion({20, 10});
	rig.instance->overlayPenUp({20, 10});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p90"), (std::vector<double>{20, 10}));
	ASSERT_FALSE(heard.empty());
	EXPECT_EQ(heard.back().first, 90U);
	// The effect's points count down from the top.
	EXPECT_EQ(heard.back().second, (Point2D{20, kHigh - 10}));
	// The point of the sample does not notify.
	heard.clear();
	rig.instance->overlayPenDown({2, 2});
	rig.instance->overlayPenMotion({6, 6});
	rig.instance->overlayPenUp({6, 6});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p7"), (std::vector<double>{6, 6}));
	EXPECT_TRUE(heard.empty());
}

TEST(InputFrames, AButtonReadsStraightFramesAtAnyTime)
{
	std::vector<PixelF> seen;
	Error unread;
	Rig rig([&](Probe& probe) {
		probe.change = [&](const Probe&, ParamChange& change) {
			for (const int frame : {0, 10}) {
				if (Error error = change.readInput(*HostTime::ofFrame(frame, change.frameRate()), [&](const ofxgrip::ImageView& view) {
					    EXPECT_EQ(view.desc.bounds, (RectI{0, 0, kWide, kHigh}));
					    seen.push_back(*reinterpret_cast<const PixelF*>(view.pixel(5, 7)));
					    return Error::none();
				    })) {
					return error;
				}
			}
			unread = change.readInput(change.currentTime(), [](const ofxgrip::ImageView&) { return Error::make(ErrorCode::Render, "stop"); });
			return Error::none();
		};
	});
	rig.instance->setInputAt("Source", 10, flat({0, 0.5f, 0, 1}, ofxgrip::Components::RGBA, {0, 0, kWide, kHigh}));
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	ASSERT_EQ(seen.size(), 2U);
	EXPECT_EQ(seen[0], (PixelF{1, 0.5f, 0, 0.5f})) << "the host's pixels are premultiplied";
	EXPECT_EQ(seen[1], (PixelF{0, 0.5f, 0, 1}));
	EXPECT_EQ(unread.code(), ErrorCode::Render);
}

TEST(InputFrames, ProgressReachesTheHostAndItsCancelTheEffect)
{
	std::vector<bool> goesOn;
	mini::Instance* host = nullptr;
	Rig rig([&](Probe& probe) {
		probe.change = [&](const Probe&, ParamChange& change) {
			const std::unique_ptr<ProgressDialog> progress = change.startProgress("Working");
			goesOn.push_back(progress->update(0.25));
			host->progressCancelled = true;
			goesOn.push_back(progress->update(0.5));
			host->progressCancelled = false;
			host->abortFlag = true;
			goesOn.push_back(progress->update(2));
			host->abortFlag = false;
			return Error::none();
		};
	});
	host = rig.instance.get();
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_EQ(goesOn, (std::vector<bool>{true, false, false}));
	EXPECT_EQ(rig.instance->progressUpdates(), (std::vector<double>{0, 0.25, 0.5, 1, 1})) << "with the start and the end";
}

TEST(SystemServices, TheLogIsTheOneOfTheEffectThatWasLoadedLast)
{
	struct Lines final : LogService {
		void log(ofxgrip::LogLevel, std::string_view line) override { lines.emplace_back(line); }
		std::vector<std::string> lines;
	};
	Lines first;
	Lines second;
	systemLog().info("nobody hears");
	{
		const SystemLogScope one(first);
		{
			const SystemLogScope two(second);
			systemLog().info("two");
		}
		systemLog().info("one");
	}
	systemLog().info("nobody hears");
	EXPECT_EQ(first.lines, Calls{"one"});
	EXPECT_EQ(second.lines, Calls{"two"});
}

TEST(SystemServices, OnlyAWebOrMailLinkOpens)
{
	SystemPaths paths("com.example.plain");
	for (const char* link : {"file:///etc/hosts", "javascript:alert(1)", "/bin/sh", ""}) {
		EXPECT_FALSE(paths.openUrl(link)) << link;
	}
	EXPECT_EQ(paths.userSupportDirectory(), ofxgrip::defaultUserSupportDirectory("com.example.plain"));
}
