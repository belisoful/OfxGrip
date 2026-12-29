// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// A Space effect through the adapter and the mini host: the scene parameters it declares, the
// source layer through the default camera, particles from an emitter in any frame order, and the
// same frame on Metal.
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/Plugin.hpp>
#include <ofxgrip/ofx/SpaceEffect.hpp>
#include <ofxgrip/ofx/Suites.hpp>

#include "ofxImageEffect.h"

#include <gtest/gtest.h>

#include <cmath>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

constexpr ParameterId kFirstSceneId = 10;

ParticleSetup fountain()
{
	ParticleSetup setup;
	setup.configuration.birthRate = 40;
	setup.configuration.lifeSpan = 3;
	setup.configuration.velocity = 0.3f;
	setup.configuration.spreadingAngle = 1.2f;
	setup.configuration.size = 0.08f;
	setup.configuration.color = {1, 0.2f, 0.1f, 1};
	setup.configuration.seed = 3;
	return setup;
}

class FountainEffect final : public SpaceEffect {
public:
	static inline bool startsAtInput{false};
	FountainEffect()
	{
		setSimulationPreroll(3);
		setSimulationStartsAtInput(startsAtInput);
	}
	Error buildParticles(const RenderContext& context, const SceneSnapshot&, std::vector<ParticleSprite>& out) override
	{
		emitter().appendSpritesAt(fountain(), renderSeconds(context), Float4x4::translation({0, -0.3f, 0.3f}), out);
		return Error::none();
	}
};

EffectManifest spaceManifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.spacetest";
	m.identity.uuid = "99999999-9999-4999-8999-999999999999";
	m.identity.name = "Space Test";
	m.identity.grouping = "OfxGrip Tests";
	m.version = Version{1, 0, 0};
	m.capabilities.depths = {BitDepth::Float};
	return m;
}

float channel(const ImageBuffer& image, int x, int y, std::size_t c)
{
	return readComponent(image.view().pixel(x, y), image.desc().depth, c);
}

int differing(const ImageBuffer& a, const ImageBuffer& b, float tolerance)
{
	int n = 0;
	const RectI bounds = a.desc().bounds;
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			for (std::size_t c = 0; c < 4; ++c) {
				if (std::fabs(channel(a, x, y, c) - channel(b, x, y, c)) > tolerance) {
					++n;
					break;
				}
			}
		}
	}
	return n;
}

class SpaceEffectTest : public ::testing::Test {
protected:
	void SetUp() override { start(HostOptions::spec()); }
	void TearDown() override
	{
		instance_.reset();
		host_.reset();
		PluginRegistry::instance().clear();
	}
	void start(HostOptions options, SceneEngineMaker maker = {})
	{
		instance_.reset();
		host_.reset();
		PluginRegistry::instance().clear();
		auto factory = std::make_unique<SpaceEffectFactoryFor<FountainEffect>>(spaceManifest(), kFirstSceneId, 1);
		ASSERT_TRUE(factory->error().ok()) << factory->error().describe();
		if (maker) {
			factory->setSceneEngineMaker(std::move(maker));
		}
		metalDeclared_ = factory->manifest().capabilities.metalRender;
		const int index = PluginRegistry::instance().registerFactory(std::move(factory));
		ASSERT_GE(index, 0);
		host_ = std::make_unique<MiniHost>(options);
		ASSERT_EQ(host_->load(PluginRegistry::instance().plugin(index), "/tmp/space.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		Project project;
		project.width = 64;
		project.height = 36;
		project.lastFrame = 96;
		instance_ = host_->createInstance(kOfxImageEffectContextFilter, project);
		ASSERT_NE(instance_, nullptr);
		source_ = makeRampImage(64, 36, BitDepth::Float);
		instance_->setInput("Source", source_);
	}
	RenderResult renderAt(Time time, GpuApi gpu = GpuApi::None)
	{
		RenderRequest request;
		request.time = time;
		request.gpu = gpu;
		return instance_->render(request);
	}
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
	std::shared_ptr<ImageBuffer> source_;
	bool metalDeclared_{false};
};

}  // namespace

TEST_F(SpaceEffectTest, DeclaresTheCameraAndLightParameters)
{
	const minihost::ParamSet* params = host_->contextParams(kOfxImageEffectContextFilter);
	ASSERT_NE(params, nullptr);
	for (const char* key : {"cameraPosition", "cameraTarget", "cameraFocalLength", "light1Kind", "light1Color"}) {
		EXPECT_NE(params->find(key), nullptr) << key;
	}
}

TEST_F(SpaceEffectTest, AnEnginesSimulationStartsAtTheInputWhenAsked)
{
	struct Asked final : SceneEngine {
		explicit Asked(std::optional<double>& start) : start_(start) {}
		std::string name() const override { return "Asked"; }
		Error render(const SceneRenderRequest& request) override
		{
			start_ = request.simulationStart;
			return request.destination.copyFrom(request.source);
		}
		std::optional<double>& start_;
	};
	std::optional<double> start{7};
	const auto maker = [&start] { return std::make_unique<Asked>(start); };
	this->start(HostOptions::spec(), maker);
	ASSERT_TRUE(renderAt(24).ok());
	EXPECT_EQ(start, std::nullopt) << "the engine's own start";
	FountainEffect::startsAtInput = true;
	this->start(HostOptions::spec(), maker);
	FountainEffect::startsAtInput = false;
	ASSERT_TRUE(renderAt(24).ok());
	EXPECT_EQ(start, std::optional<double>(-3));
}

TEST_F(SpaceEffectTest, TellsTheHostThatItsImageChangesWithTheTime)
{
	ASSERT_EQ(instance_->clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(instance_->frameVarying());
}

TEST_F(SpaceEffectTest, TheDefaultCameraShowsTheSourceBeforeTheParticlesStart)
{
	const RenderResult result = renderAt(0);
	ASSERT_TRUE(result.ok());
	EXPECT_EQ(differing(result.image, *source_, 1e-3f), 0);
}

TEST_F(SpaceEffectTest, ParticlesRenderTheSameInAnyFrameOrder)
{
	const RenderResult first = renderAt(48);
	ASSERT_TRUE(first.ok());
	EXPECT_GT(differing(first.image, *source_, 0.05f), 20) << "the fountain draws over the layer";
	ASSERT_TRUE(renderAt(72).ok());
	ASSERT_TRUE(renderAt(12).ok());
	const RenderResult again = renderAt(48);
	ASSERT_TRUE(again.ok());
	EXPECT_EQ(differing(first.image, again.image, 0.0f), 0);
}

TEST_F(SpaceEffectTest, MetalFramesMatchCpuFrames)
{
	HostOptions options = HostOptions::spec();
	options.metalRenderSupported = true;
	start(options);
	const RenderResult cpu = renderAt(48);
	ASSERT_TRUE(cpu.ok());
	const RenderResult metal = renderAt(48, GpuApi::Metal);
	ASSERT_TRUE(metal.ok());
	if (metal.gpu != GpuApi::Metal) {
		GTEST_SKIP() << "The frames were not handed in Metal";
	}
	EXPECT_LE(differing(cpu.image, metal.image, 1e-3f), 64 * 36 / 100);
}

TEST_F(SpaceEffectTest, OpenCLFramesMatchCpuFrames)
{
	HostOptions options = HostOptions::spec();
	options.openCLRenderSupported = true;
	start(options);
	const RenderResult cpu = renderAt(48);
	ASSERT_TRUE(cpu.ok());
	const RenderResult openCL = renderAt(48, GpuApi::OpenCL);
	ASSERT_TRUE(openCL.ok());
	if (openCL.gpu != GpuApi::OpenCL) {
		GTEST_SKIP() << "The frames were not handed in OpenCL";
	}
	EXPECT_LE(differing(cpu.image, openCL.image, 1e-3f), 64 * 36 / 100);
}

TEST_F(SpaceEffectTest, ASceneKitFactoryDrawsTheKernelsFramesOnTheCpu)
{
	const RenderResult kernelStart = renderAt(0);
	const RenderResult kernelFountain = renderAt(48);
	ASSERT_TRUE(kernelStart.ok());
	ASSERT_TRUE(kernelFountain.ok());
	HostOptions options = HostOptions::spec();
	options.metalRenderSupported = true;
	start(options, [] { return makeSceneKitEngine(); });
	EXPECT_FALSE(metalDeclared_);
	const RenderResult sceneStart = renderAt(0);
	const RenderResult sceneFountain = renderAt(48);
	ASSERT_TRUE(sceneStart.ok());
	ASSERT_TRUE(sceneFountain.ok());
	EXPECT_EQ(sceneFountain.gpu, GpuApi::None);
	EXPECT_EQ(differing(sceneStart.image, kernelStart.image, 2e-3f), 0);
	// The sprites are about 3 px across, so edge coverage separates SceneKit's rasterizer from
	// the kernel's four samples per pixel.
	EXPECT_LE(differing(sceneFountain.image, kernelFountain.image, 0.5f), 64 * 36 / 200);
	EXPECT_LE(differing(sceneFountain.image, kernelFountain.image, 0.25f), 64 * 36 / 25);
	EXPECT_GT(differing(sceneFountain.image, *source_, 0.05f), 20) << "the fountain draws over the layer";
}

TEST_F(SpaceEffectTest, HalfResolutionShowsTheSameScene)
{
	for (const bool sceneKit : {false, true}) {
		if (sceneKit) {
			start(HostOptions::spec(), [] { return makeSceneKitEngine(); });
		}
		const RenderResult full = renderAt(48);
		if (sceneKit && !full.ok()) {
			GTEST_SKIP() << "No SceneKit engine renders here";
		}
		ASSERT_TRUE(full.ok());
		RenderRequest request;
		request.time = 48;
		request.renderScale = {0.5, 0.5};
		const RenderResult half = instance_->render(request);
		ASSERT_TRUE(half.ok());
		ASSERT_EQ(half.image.desc().bounds.width(), 32);
		ASSERT_EQ(half.image.desc().bounds.height(), 18);
		double difference = 0;
		for (int y = 0; y < 18; ++y) {
			for (int x = 0; x < 32; ++x) {
				for (std::size_t c = 0; c < 4; ++c) {
					const float mean = (channel(full.image, 2 * x, 2 * y, c) + channel(full.image, 2 * x + 1, 2 * y, c) + channel(full.image, 2 * x, 2 * y + 1, c) + channel(full.image, 2 * x + 1, 2 * y + 1, c)) / 4;
					difference += std::fabs(channel(half.image, x, y, c) - mean);
				}
			}
		}
		EXPECT_LT(difference / (32 * 18 * 4), 0.02) << (sceneKit ? "SceneKit" : "kernel");
	}
}

TEST_F(SpaceEffectTest, TilesShowTheSceneOfTheWholeFrame)
{
	instance_->setParam("cameraPosition", {0.6, 0.3, 1.5});
	const RenderResult whole = renderAt(48);
	ASSERT_TRUE(whole.ok());
	EXPECT_GT(differing(whole.image, *source_, 0.05f), 64 * 36 / 4) << "the camera moved";
	RenderRequest request;
	request.time = 48;
	request.tileSize = 16;
	const RenderResult tiled = instance_->render(request);
	ASSERT_TRUE(tiled.ok());
	EXPECT_GT(tiled.tileCount, 1);
	EXPECT_EQ(differing(whole.image, tiled.image, 1e-5f), 0);

	minihost::PropSet in;
	in.setDouble(kOfxPropTime, 48.0);
	in.setDoubles(kOfxImageEffectPropRenderScale, {1.0, 1.0});
	in.setDoubles(kOfxImageEffectPropRegionOfInterest, {16, 16, 32, 32});
	minihost::PropSet out;
	EXPECT_EQ(instance_->send(kOfxImageEffectActionGetRegionsOfInterest, in, out), kOfxStatOK);
	EXPECT_EQ(out.getDoubles("OfxImageClipPropRoI_Source"), (std::vector<double>{0, 0, 64, 36}));
}

TEST(SpaceHostCamera, TheAdapterProbesNukesCameraSuite)
{
	MiniHost plain(HostOptions::spec());
	Suites without;
	ASSERT_TRUE(without.fetch(plain.ofxHost()).ok());
	EXPECT_FALSE(without.availability().camera);

	HostOptions options = HostOptions::spec();
	options.cameraSuite = true;
	MiniHost withCamera(options);
	Suites with;
	ASSERT_TRUE(with.fetch(withCamera.ofxHost()).ok());
	EXPECT_TRUE(with.availability().camera);
}
