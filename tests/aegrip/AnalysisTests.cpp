// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The analysis of a layer's frames, and the records it stores, without a host.
#include "../TestEnvironment.hpp"
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/features/Analysis.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

using namespace sample;

using ofxgrip::FrameData;
using ofxgrip::PathService;

namespace {

/*! A progress window that the user cancels at an update. */
class Progress final : public ProgressDialog {
public:
	Progress(std::vector<double>& updates, std::size_t cancelAt) : updates_(updates), cancelAt_(cancelAt) {}
	bool update(double fraction) override
	{
		updates_.push_back(fraction);
		return updates_.size() <= cancelAt_;
	}

private:
	std::vector<double>& updates_;
	std::size_t cancelAt_;
};

/*! Ten frames of one pixel, whose red is the time in frames. */
struct Film {
	std::vector<double> updates;
	std::size_t cancelAt{1000};
	Error failure;
	double failsAt{-1};

	AnalysisInput input()
	{
		return {0, 9,
		        [this](Time time, const InputUse& use) {
			        if (time == failsAt) {
				        return failure;
			        }
			        float pixel[4]{static_cast<float>(time), 0, 0, 1};
			        ImageView view;
			        view.desc.bounds = {0, 0, 1, 1};
			        view.data = reinterpret_cast<std::uint8_t*>(pixel);
			        view.rowBytes = sizeof pixel;
			        return use(view);
		        },
		        [this](const std::string&) { return std::make_unique<Progress>(updates, cancelAt); }};
	}
};

/*! Stores the red of each frame with an even index. */
class EvenReds final : public AnalysisPass {
public:
	void began(Time first) override { start = first; }
	Error analyze(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store) override
	{
		times.push_back(time);
		record = Bytes{static_cast<std::uint8_t>(reinterpret_cast<const float*>(frame.data)[0])};
		store = frameIndex % 2 == 0;
		return Error::none();
	}
	Error ended() override
	{
		++ends;
		return endError;
	}
	double start{-1};
	std::vector<double> times;
	int ends{0};
	Error endError;
};

/*! A host that renders the layer. */
class RenderingHost final : public TableHost {
public:
	Error readInput(HostTime time, const InputUse& use) override
	{
		frames.push_back(time);
		return film.input().read(time.frames(frameRate()), use);
	}
	Film film;
	std::vector<HostTime> frames;
};

class Paths final : public PathService {
public:
	explicit Paths(std::filesystem::path root) : root_(std::move(root)) {}
	std::filesystem::path cacheDirectory() override { return root_; }
	std::filesystem::path userSupportDirectory() override { return root_; }
	std::filesystem::path logDirectory() override { return root_; }

private:
	std::filesystem::path root_;
};

/*! An effect that analyzes at a click. */
class Analyzer final : public Effect {
public:
	ButtonParam go;
	Analysis* analysis{nullptr};
	std::shared_ptr<PathService> paths;
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Analyzer";
		descriptor.matchName = "com.example.analyzer";
		descriptor.category = "Samples";
		analysis = &descriptor.add<Analysis>(paths);
	}
	void declareParams(ParamDeclarations& params) override { go = params.button(1, "Go"); }
};

/*! A pass that stores a record above the limit for the project. */
class Large final : public AnalysisPass {
public:
	Error analyze(const ImageView&, Time, long frameIndex, Bytes& record, bool& store) override
	{
		record.assign(FrameData::kDefaultSpillThreshold + 1, static_cast<std::uint8_t>(frameIndex + mark));
		store = frameIndex == 0;
		return Error::none();
	}
	int mark{1};
};

}  // namespace

TEST(AnalysisRun, ItReadsEveryFrameAndKeepsWhatThePassStores)
{
	Film film;
	EvenReds pass;
	FrameData data;
	const AnalysisResult result = runAnalysis(film.input(), {}, pass, data);
	EXPECT_TRUE(result.error.ok()) << result.error.describe();
	EXPECT_EQ(result.framesAnalyzed, 10);
	EXPECT_EQ(result.framesStored, 5);
	EXPECT_EQ(data.frames(), (std::vector<long>{0, 2, 4, 6, 8}));
	EXPECT_EQ(data.at(4), Bytes{4});
	EXPECT_EQ(pass.start, 0);
	EXPECT_EQ(pass.ends, 1);
	EXPECT_EQ(film.updates.front(), 0);
	EXPECT_EQ(film.updates.size(), 10u);
}

TEST(AnalysisRun, ItRunsBackwardInSteps)
{
	Film film;
	EvenReds pass;
	FrameData data;
	AnalysisRequest request;
	request.first = 2;
	request.last = 7;
	request.step = 2.5;
	request.backward = true;
	runAnalysis(film.input(), request, pass, data);
	EXPECT_EQ(pass.start, 7);
	EXPECT_EQ(pass.times, (std::vector<double>{7, 4.5, 2}));
	EXPECT_EQ(data.frames(), (std::vector<long>{2, 4}));
}

TEST(AnalysisRun, ACancelKeepsTheRecordsSoFar)
{
	Film film;
	film.cancelAt = 3;
	EvenReds pass;
	FrameData data;
	const AnalysisResult result = runAnalysis(film.input(), {}, pass, data);
	EXPECT_TRUE(result.aborted);
	EXPECT_TRUE(result.error.ok());
	EXPECT_EQ(result.framesAnalyzed, 3);
	EXPECT_EQ(pass.ends, 1);
	film = {};
	film.failsAt = 2;
	film.failure = Error::cancelled();
	const AnalysisResult stopped = runAnalysis(film.input(), {}, pass, data);
	EXPECT_TRUE(stopped.aborted) << "the user stopped the host's render";
	EXPECT_TRUE(stopped.error.ok());
}

TEST(AnalysisRun, AnErrorNamesItsFrameAndStillEndsThePass)
{
	Film film;
	film.failsAt = 4;
	film.failure = Error::make(ErrorCode::HostCall, "No frame");
	EvenReds pass;
	FrameData data;
	const AnalysisResult result = runAnalysis(film.input(), {}, pass, data);
	EXPECT_EQ(result.error.code(), ErrorCode::HostCall);
	EXPECT_EQ(result.framesAnalyzed, 4);
	EXPECT_EQ(pass.ends, 1);
	film.failsAt = -1;
	pass.endError = Error::make(ErrorCode::Failed, "End");
	EXPECT_EQ(runAnalysis(film.input(), {}, pass, data).error.code(), ErrorCode::Failed);
	AnalysisRequest empty;
	empty.first = 5;
	empty.last = 4;
	EXPECT_EQ(runAnalysis(film.input(), empty, pass, data).error.code(), ErrorCode::Value);
	empty.last = 1e30;
	EXPECT_EQ(runAnalysis(film.input(), empty, pass, data).error.code(), ErrorCode::Value);
}

TEST(AnalysisFeature, AClickStoresRecordsThatFollowUndo)
{
	auto owned = std::make_unique<Analyzer>();
	const Analyzer& effect = *owned;
	std::vector<Error> problems;
	const auto declaration = EffectDeclaration::make([&owned] { return std::move(owned); }, problems);
	ASSERT_NE(declaration, nullptr);
	RenderingHost host;
	Instance instance = Instance::create(nullptr);
	ParamChange change(1, instance, declaration->params(), host);
	const InstanceState before = change.value(kInstanceState);
	EXPECT_EQ(effect.analysis->records(before), nullptr);
	EvenReds pass;
	AnalysisRequest request;
	request.last = 5;
	const AnalysisResult result = effect.analysis->run(change, request, pass);
	ASSERT_TRUE(result.error.ok()) << result.error.describe();
	EXPECT_EQ(host.frames.size(), 6u);
	EXPECT_EQ(host.frames.back(), HostTime(5, 24));
	const InstanceState after = change.value(kInstanceState);
	const auto records = effect.analysis->records(after);
	ASSERT_NE(records, nullptr);
	EXPECT_EQ(records->frames(), (std::vector<long>{0, 2, 4}));
	EXPECT_NEAR(records->frameDuration, 1.0 / 24, 1e-12);
	EXPECT_EQ(effect.analysis->records(after), records) << "decoded once";

	request.first = 6;
	request.last = 8;
	request.clearFirst = false;
	ASSERT_TRUE(effect.analysis->run(change, request, pass).error.ok());
	EXPECT_EQ(effect.analysis->records(change.value(kInstanceState))->frames(), (std::vector<long>{0, 2, 4, 6, 8}));
	EXPECT_EQ(effect.analysis->records(after)->frames().size(), 3u) << "undo brings the state before it back";

	host.film.failsAt = 7;
	host.film.failure = Error::make(ErrorCode::HostCall, "No frame");
	request.clearFirst = true;
	EXPECT_FALSE(effect.analysis->run(change, request, pass).error.ok());
	EXPECT_EQ(effect.analysis->records(change.value(kInstanceState))->frames().size(), 5u) << "a failed pass stores nothing";
	InstanceState broken;
	broken.entries.emplace(std::string(Analysis::kStateKey), Bytes{1, 2, 3});
	EXPECT_EQ(effect.analysis->records(broken), nullptr);
}

TEST(AnalysisFeature, AHostWithoutFramesSaysSo)
{
	auto owned = std::make_unique<Analyzer>();
	const Analyzer& effect = *owned;
	std::vector<Error> problems;
	const auto declaration = EffectDeclaration::make([&owned] { return std::move(owned); }, problems);
	TableHost host;
	Instance instance = Instance::create(nullptr);
	ParamChange change(1, instance, declaration->params(), host);
	EvenReds pass;
	EXPECT_EQ(effect.analysis->run(change, {}, pass).error.code(), ErrorCode::Unsupported);
	EXPECT_TRUE(change.startProgress("Title")->update(0.5));
}

TEST(AnalysisFeature, ALargeRecordOfAnEarlierPassStaysForUndo)
{
	const std::filesystem::path folder = ::testing::TempDir() + "ofxgrip-aegrip-analysis-" + ofxgrip::testing::currentTestTag();
	const StoredFrames frames("key", std::make_shared<Paths>(folder), "analysis");
	Film film;
	Large pass;
	FrameData first = frames.make();
	runAnalysis(film.input(), {}, pass, first);
	const Bytes savedFirst = StoredFrames::encode(first);
	EXPECT_LT(savedFirst.size(), 1000u) << "the project keeps a name";
	pass.mark = 9;
	FrameData second = frames.make();
	runAnalysis(film.input(), {}, pass, second);
	const Bytes savedSecond = StoredFrames::encode(second);
	EXPECT_EQ(frames.read(savedFirst)->at(0)->front(), 1);
	EXPECT_EQ(frames.read(savedSecond)->at(0)->front(), 9);
	FrameData copied = frames.copy(*frames.read(savedFirst));
	EXPECT_NE(copied.instanceUuid, first.instanceUuid);
	EXPECT_EQ(copied.at(0), first.at(0));
}

TEST(AnalysisFeature, AClickInTheHostAnalyzesItsFramesAndTheProjectKeepsThem)
{
	auto analysis = std::make_shared<Analysis*>(nullptr);
	auto result = std::make_shared<AnalysisResult>();
	EffectRig rig([=] {
		struct Clicked final : Effect {
			std::shared_ptr<Analysis*> analysis;
			std::shared_ptr<AnalysisResult> result;
			void setup(EffectDescriptor& descriptor) override
			{
				descriptor.name = "Analyzer";
				descriptor.matchName = "com.example.analyzer";
				descriptor.category = "Samples";
				*analysis = &descriptor.add<Analysis>(nullptr);
			}
			void declareParams(ParamDeclarations& params) override { params.button(1, "Go"); }
			Error paramChanged(ParamChange& change) const override
			{
				EvenReds pass;
				AnalysisRequest request;
				request.first = 3;
				*result = (*analysis)->run(change, request, pass);
				return Error::none();
			}
			Error render(const RenderFrame& frame) const override
			{
				const auto records = (*analysis)->records(frame.value(kInstanceState));
				const float level = records == nullptr ? 0.0f : static_cast<float>(records->frames().size()) / 100;
				return frame.forEachPixel([level](int, int) { return PixelF{level, 0, 0, 1}; });
			}
		};
		auto effect = std::make_unique<Clicked>();
		effect->analysis = analysis;
		effect->result = result;
		return effect;
	});
	rig.instance->progressCancelled = true;
	ASSERT_EQ(rig.instance->instanceChanged("p1", 0), kOfxStatOK);
	EXPECT_TRUE(result->aborted) << "the user pressed Cancel";
	EXPECT_LT(result->framesAnalyzed, 46);
	rig.instance->progressCancelled = false;
	ASSERT_EQ(rig.instance->instanceChanged("p1", 0), kOfxStatOK);
	ASSERT_TRUE(result->error.ok()) << result->error.describe();
	EXPECT_EQ(result->framesAnalyzed, 46) << "from frame 3 to the project's last one, 48";
	EXPECT_EQ(result->framesStored, 23);
	expectPixel(rig.instance->render({}), 5, 5, {0.23f, 0, 0, 1});
	rig.reopen();
	expectPixel(rig.instance->render({}), 5, 5, {0.23f, 0, 0, 1});
}
