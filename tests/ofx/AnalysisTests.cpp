// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The analysis records and their pass on a native effect, and their place on a manifest-based one,
// through the mini host.
#include <ofxgrip/core/AnalysisExtension.hpp>
#include <ofxgrip/ofx/features/Analysis.hpp>

#include "FeatureRig.hpp"

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

Analysis* gAnalysis = nullptr;
AnalysisRequest gRequest;
AnalysisResult gResult;
std::vector<Time> gTimes;
std::function<Error(long, Bytes&, bool&)> gWork;

/*! Runs a pass when the user presses the button. */
class Button final : public Component {
public:
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override
	{
		if (change.name == "analyze") {
			gTimes.clear();
			gResult = gAnalysis->run(effect, gRequest, [](const ImageView& frame, Time time, long index, Bytes& record, bool& store) {
				EXPECT_EQ(frame.desc.bounds.x2, 8);
				gTimes.push_back(time);
				return gWork(index, record, store);
			});
		}
		return Error::none();
	}
};

void analyzed(ContextDescriptor& context)
{
	context.params().addPushButton("analyze").label("Analyze");
	gAnalysis = &context.add<Analysis>();
	context.add<Button>();
}

class AnalysisFeature : public ::testing::Test {
protected:
	void SetUp() override
	{
		gRequest = AnalysisRequest{};
		gWork = [](long index, Bytes& record, bool& store) {
			record = Bytes{static_cast<std::uint8_t>(index)};
			store = index != 2;
			return Error::none();
		};
	}
	static void press(NativeRig& rig) { ASSERT_EQ(rig.instance->instanceChanged("analyze"), kOfxStatOK); }
};

}  // namespace

TEST_F(AnalysisFeature, StoresTheRecordsOfAPass)
{
	NativeRig rig(analyzed);
	rig.instance->setInput("Source", minihost::makeRampImage(8, 4, BitDepth::Float));
	EXPECT_FALSE(gAnalysis->loadedFromDocument());
	EXPECT_FALSE(gAnalysis->data().instanceUuid.empty());
	EXPECT_DOUBLE_EQ(gAnalysis->data().frameDuration, 1.0 / rig.project.frameRate);
	EXPECT_EQ(gAnalysis->data().spillDirectory().filename(), "analysis");
	EXPECT_FALSE(gAnalysis->recordAt(0).has_value());
	gRequest.last = 3;
	press(rig);
	EXPECT_TRUE(gResult.error.ok()) << gResult.error.describe();
	EXPECT_EQ(gResult.framesAnalyzed, 4);
	EXPECT_EQ(gResult.framesStored, 3);
	EXPECT_EQ(gTimes, (std::vector<Time>{0, 1, 2, 3}));
	EXPECT_EQ(gAnalysis->recordAt(2.9), Bytes{1});
	EXPECT_EQ(gAnalysis->recordAt(3), Bytes{3});
	EXPECT_FALSE(gAnalysis->recordAt(-1).has_value());
	EXPECT_DOUBLE_EQ(rig.instance->progressUpdates().back(), 1.0);
}

TEST_F(AnalysisFeature, KeepsTheRecordsInTheProject)
{
	NativeRig rig(analyzed);
	rig.instance->setInput("Source", minihost::makeRampImage(8, 4, BitDepth::Float));
	gRequest.last = 1;
	press(rig);
	const std::string uuid = gAnalysis->data().instanceUuid;
	std::map<std::string, Bytes> blobs = rig.saved();
	ASSERT_EQ(blobs.count(std::string(Analysis::kPersistenceKey)), 1u);
	// A record set outside a pass is saved at the sync.
	gAnalysis->data().set(9, Bytes{9});
	ASSERT_EQ(rig.instance->syncPrivateData(), kOfxStatOK);
	blobs = rig.saved();
	rig.openWith(blobs);
	EXPECT_TRUE(gAnalysis->loadedFromDocument());
	EXPECT_EQ(gAnalysis->data().instanceUuid, uuid);
	EXPECT_EQ(gAnalysis->data().frames(), (std::vector<long>{0, 1, 9}));
	blobs[std::string(Analysis::kPersistenceKey)] = Bytes{1, 2};
	rig.openWith(blobs);
	EXPECT_FALSE(gAnalysis->loadedFromDocument());
	EXPECT_EQ(gAnalysis->data().size(), 0u);
}

TEST_F(AnalysisFeature, RunsBackwardWithAStepAndKeepsEarlierRecordsOnRequest)
{
	NativeRig rig(analyzed);
	rig.instance->setInput("Source", minihost::makeRampImage(8, 4, BitDepth::Float));
	gRequest.first = 1;
	gRequest.last = 5;
	gRequest.step = 2;
	gRequest.backward = true;
	press(rig);
	EXPECT_EQ(gTimes, (std::vector<Time>{5, 3, 1}));
	gRequest.first = gRequest.last = 7;
	gRequest.clearFirst = false;
	press(rig);
	EXPECT_EQ(gAnalysis->data().frames(), (std::vector<long>{1, 3, 5, 7}));
	gRequest.clearFirst = true;
	press(rig);
	EXPECT_EQ(gAnalysis->data().frames(), std::vector<long>{7});
}

TEST_F(AnalysisFeature, ReportsWhatStopsAPass)
{
	NativeRig rig(analyzed);
	gRequest.clip = "Nope";
	press(rig);
	EXPECT_EQ(gResult.error.code(), ErrorCode::NotFound);
	gRequest = AnalysisRequest{};
	gRequest.first = 1e9;
	press(rig);
	EXPECT_EQ(gResult.error.code(), ErrorCode::Value);
	gRequest = AnalysisRequest{};
	rig.instance->disconnect("Source");
	press(rig);
	EXPECT_EQ(gResult.error.code(), ErrorCode::HostCall);
	rig.instance->setInput("Source", minihost::makeRampImage(8, 4, BitDepth::Float));
	rig.instance->abortFlag = true;
	press(rig);
	rig.instance->abortFlag = false;
	EXPECT_TRUE(gResult.aborted);
	EXPECT_TRUE(gResult.error.ok());
	// Cancel in the progress window.
	rig.instance->progressCancelled = true;
	press(rig);
	rig.instance->progressCancelled = false;
	EXPECT_TRUE(gResult.aborted);
	EXPECT_TRUE(gResult.error.ok());
	EXPECT_EQ(gResult.framesAnalyzed, 1);
	gWork = [](long, Bytes&, bool&) { return Error::make(ErrorCode::Failed, "no"); };
	press(rig);
	EXPECT_EQ(gResult.error.code(), ErrorCode::Failed);
	EXPECT_EQ(gResult.framesAnalyzed, 0);
}

TEST_F(AnalysisFeature, AManifestEffectSavesWhatAnEarlierObserverOfTheFlushWrote)
{
	EffectManifest m;
	m.properties["analysis"] = Value(true);
	m.parameters.push_back(ParameterSpec::floatParam(1, "gain", "Gain", 1, 0, 2));
	Effect* effect = nullptr;
	ManifestRig rig(m, [&](ExtensionSystem& system) {
		system.load(std::make_unique<EventProbe>("write", EventId::Flush, kPriorityFrameworkFlush - 1, [&](Event&) {
			if (effect != nullptr) {
				effect->analysis()->set(4, Bytes{4});
			}
		}));
	});
	effect = &rig.effect();
	ASSERT_NE(effect->analysisFeature(), nullptr);
	EXPECT_EQ(effect->analysisExtension(), effect->analysisFeature());
	rig.edit("gain", 2);
	FrameData stored;
	ASSERT_TRUE(FrameData::decode(rig.saved().at(std::string(Analysis::kPersistenceKey)), {}, stored).ok());
	EXPECT_EQ(stored.frames(), std::vector<long>{4});
	effect = nullptr;
}

TEST_F(AnalysisFeature, AManifestEffectSavesWhenAnEditCloses)
{
	EffectManifest m;
	m.properties["analysis"] = Value(true);
	m.parameters.push_back(ParameterSpec::floatParam(1, "gain", "Gain", 1, 0, 2));
	ManifestRig rig(m);
	rig.effect().analysis()->set(4, Bytes{4});
	{
		const EditScope edit = rig.effect().edit("Analyze");
	}
	FrameData stored;
	ASSERT_TRUE(FrameData::decode(rig.saved().at(std::string(Analysis::kPersistenceKey)), {}, stored).ok());
	EXPECT_EQ(stored.frames(), std::vector<long>{4});
}

TEST_F(AnalysisFeature, APassLeavesTheFilesADuplicateNames)
{
	const Bytes first(200, 1);
	const Bytes second(200, 2);
	const Bytes* made = &first;
	gWork = [&made](long, Bytes& record, bool& store) {
		record = *made;
		store = true;
		return Error::none();
	};
	NativeRig rig(analyzed);
	rig.instance->setInput("Source", minihost::makeRampImage(8, 4, BitDepth::Float));
	gAnalysis->data().setSpillThreshold(100);
	gRequest.last = 1;
	press(rig);
	ASSERT_TRUE(gAnalysis->data().isSpilled(0));
	const std::string uuid = gAnalysis->data().instanceUuid;
	const std::map<std::string, Bytes> project = rig.saved();

	// Another pass writes files of its own, so the saved project still opens with its records.
	made = &second;
	press(rig);
	EXPECT_NE(gAnalysis->data().instanceUuid, uuid);
	EXPECT_EQ(gAnalysis->recordAt(0), second);
	rig.openWith(project);
	EXPECT_EQ(gAnalysis->data().instanceUuid, uuid);
	EXPECT_EQ(gAnalysis->recordAt(0), first);

	// A pass that adds a record keeps the others, in files of its own.
	gAnalysis->data().setSpillThreshold(100);
	gRequest.first = gRequest.last = 5;
	gRequest.clearFirst = false;
	rig.instance->setInput("Source", minihost::makeRampImage(8, 4, BitDepth::Float));
	press(rig);
	ASSERT_TRUE(gResult.error.ok()) << gResult.error.describe();
	EXPECT_EQ(gAnalysis->recordAt(0), first);
	EXPECT_EQ(gAnalysis->recordAt(5), second);
	rig.openWith(project);
	EXPECT_EQ(gAnalysis->data().frames(), (std::vector<long>{0, 1}));
	EXPECT_EQ(gAnalysis->recordAt(1), first);
}
