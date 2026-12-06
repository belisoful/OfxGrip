// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The inter-particle force on SceneKit particle systems: which systems a field binds, and a cloud
// that contracts under its own gravity through either the modifier or the field.
#include <ofxgrip/core/InteractionField.hpp>
#include <ofxgrip/core/SceneEngine.hpp>

#import <Metal/Metal.h>
#import <SceneKit/SceneKit.h>

#include <gtest/gtest.h>

#include <cmath>
#include <memory>

using namespace ofxgrip;

namespace {

ParticleInteraction attraction()
{
	ParticleInteraction interaction = ParticleInteraction::gravity(0.02);
	interaction.softening = 0.05;
	return interaction;
}

/*! A burst of particles at rest, filling a unit sphere, that live past the test. */
SCNParticleSystem* cloud()
{
	SCNParticleSystem* system = [SCNParticleSystem particleSystem];
	system.emitterShape = [SCNSphere sphereWithRadius:1];
	system.birthLocation = SCNParticleBirthLocationVolume;
	system.birthRate = 100;
	system.emissionDuration = 0.03;
	system.loops = NO;
	system.particleLifeSpan = 100;
	system.particleVelocity = 0;
	system.particleSize = 0.01;
	system.affectedByGravity = NO;
	return system;
}

/*! The mean distance of the particles from their centroid after half a second, recorded after each
    step's dynamics. */
double spreadAfterHalfASecond(SCNScene* scene, SCNParticleSystem* system)
{
	auto spread = std::make_shared<double>(-1);
	[system addModifierForProperties:@[SCNParticlePropertyPosition]
	                         atStage:SCNParticleModifierStagePostDynamics
	                       withBlock:^(void** data, size_t* stride, NSInteger start, NSInteger end, float) {
		if (end - start < 2) {
			return;
		}
		double cx = 0, cy = 0, cz = 0;
		const auto position = [&](NSInteger i) {
			return reinterpret_cast<const float*>(static_cast<const char*>(data[0]) + stride[0] * static_cast<std::size_t>(i));
		};
		for (NSInteger i = start; i < end; ++i) {
			cx += position(i)[0];
			cy += position(i)[1];
			cz += position(i)[2];
		}
		const double n = static_cast<double>(end - start);
		cx /= n;
		cy /= n;
		cz /= n;
		double sum = 0;
		for (NSInteger i = start; i < end; ++i) {
			const double dx = position(i)[0] - cx;
			const double dy = position(i)[1] - cy;
			const double dz = position(i)[2] - cz;
			sum += std::sqrt(dx * dx + dy * dy + dz * dz);
		}
		*spread = sum / n;
	}];
	SCNNode* camera = [SCNNode node];
	camera.camera = [SCNCamera camera];
	camera.position = SCNVector3Make(0, 0, 5);
	[scene.rootNode addChildNode:camera];
	SCNRenderer* renderer = [SCNRenderer rendererWithDevice:MTLCreateSystemDefaultDevice() options:nil];
	renderer.scene = scene;
	renderer.pointOfView = camera;
	// SceneKit steps particles when it draws a frame.
	for (int step = 0; step <= 15; ++step) {
		@autoreleasepool {
			[renderer snapshotAtTime:step / 30.0 withSize:CGSizeMake(4, 4) antialiasingMode:SCNAntialiasingModeNone];
		}
	}
	return *spread;
}

}  // namespace

TEST(SceneKitInteraction, AFieldBindsTheSystemsWithoutTheirOwnInteraction)
{
	SCNNode* root = [SCNNode node];
	SCNNode* first = [SCNNode node];
	SCNNode* second = [SCNNode node];
	[root addChildNode:first];
	[first addChildNode:second];
	SCNParticleSystem* bound = cloud();
	SCNParticleSystem* own = cloud();
	[first addParticleSystem:bound];
	[second addParticleSystem:own];
	EXPECT_TRUE(setSceneKitParticleInteraction((__bridge void*)own, attraction()));

	EXPECT_EQ(installSceneKitInteractionField((__bridge void*)root, attraction()), 1u);
	ASSERT_NE(root.physicsField, nil);
	EXPECT_TRUE(bound.affectedByPhysicsFields);
	const std::shared_ptr<InteractionField> state = sceneKitInteractionFieldState((__bridge void*)root.physicsField);
	ASSERT_NE(state, nullptr);
	EXPECT_EQ(state->sourceCount(), 1u);
	EXPECT_EQ(sceneKitInteractionFieldState((__bridge void*)[SCNPhysicsField dragField]), nullptr);
}

TEST(SceneKitInteraction, BindingAgainMovesASystemToTheNewField)
{
	SCNNode* outer = [SCNNode node];
	SCNNode* inner = [SCNNode node];
	[outer addChildNode:inner];
	SCNParticleSystem* system = cloud();
	[inner addParticleSystem:system];
	ASSERT_EQ(installSceneKitInteractionField((__bridge void*)inner, attraction()), 1u);
	const std::shared_ptr<InteractionField> first = sceneKitInteractionFieldState((__bridge void*)inner.physicsField);
	ASSERT_EQ(installSceneKitInteractionField((__bridge void*)outer, attraction()), 1u);
	const std::shared_ptr<InteractionField> second = sceneKitInteractionFieldState((__bridge void*)outer.physicsField);
	EXPECT_EQ(first->sourceCount(), 0u);
	EXPECT_EQ(second->sourceCount(), 1u);

	EXPECT_TRUE(setSceneKitParticleInteraction((__bridge void*)system, attraction()));
	EXPECT_EQ(second->sourceCount(), 0u);
	EXPECT_FALSE(setSceneKitParticleInteraction((__bridge void*)system, std::nullopt));
}

TEST(SceneKitInteraction, ACloudContractsUnderItsOwnGravity)
{
	const auto run = [](int mode) {
		SCNScene* scene = [SCNScene scene];
		SCNNode* node = [SCNNode node];
		[scene.rootNode addChildNode:node];
		SCNParticleSystem* system = cloud();
		[node addParticleSystem:system];
		if (mode == 1) {
			setSceneKitParticleInteraction((__bridge void*)system, attraction());
		}
		if (mode == 2) {
			installSceneKitInteractionField((__bridge void*)scene.rootNode, attraction());
		}
		return spreadAfterHalfASecond(scene, system);
	};
	const double free = run(0);
	ASSERT_GT(free, 0.0) << "SceneKit stepped no particles";
	const double modifier = run(1);
	const double field = run(2);
	EXPECT_LT(modifier, free * 0.9) << modifier << " vs " << free;
	EXPECT_LT(field, free * 0.9) << field << " vs " << free;
}
