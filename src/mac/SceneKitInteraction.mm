// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The inter-particle force on SceneKit particle systems: FxGrip's `SCNParticleSystem
// (FxGripInteraction)` and `SCNPhysicsField (FxGripInteraction)` over core's `InteractionField`.
// The module defines no Objective-C class, so blocks carry the C++ state as associated objects:
// a block retains what it captures and releases it with the object it is attached to.
#import <SceneKit/SceneKit.h>
#import <objc/runtime.h>

#include <ofxgrip/core/InteractionField.hpp>
#include <ofxgrip/core/SceneEngine.hpp>

#include <memory>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace {

char kFieldKey;
char kBoundFieldKey;
char kOwnInteractionKey;

using FieldHandle = std::shared_ptr<InteractionField> (^)(void);

std::shared_ptr<InteractionField> attachedField(id object, const void* key)
{
	FieldHandle handle = objc_getAssociatedObject(object, key);
	return handle != nil ? handle() : nullptr;
}

void attachField(id object, const void* key, std::shared_ptr<InteractionField> field)
{
	FieldHandle handle = nil;
	if (field) {
		handle = ^{
			return field;
		};
	}
	objc_setAssociatedObject(object, key, handle, OBJC_ASSOCIATION_COPY_NONATOMIC);
}

// One modifier's gather buffers. They grow to the largest count seen.
struct Gather {
	std::vector<Float3> positions;
	std::vector<Float3> velocities;

	void read(void** data, const size_t* stride, NSInteger start, NSInteger end)
	{
		const auto n = static_cast<std::size_t>(end - start);
		positions.resize(n);
		velocities.resize(n);
		for (std::size_t i = 0; i < n; ++i) {
			const std::size_t index = static_cast<std::size_t>(start) + i;
			const auto* p = reinterpret_cast<const float*>(static_cast<const char*>(data[0]) + stride[0] * index);
			const auto* v = reinterpret_cast<const float*>(static_cast<const char*>(data[1]) + stride[1] * index);
			positions[i] = {p[0], p[1], p[2]};
			velocities[i] = {v[0], v[1], v[2]};
		}
	}
};

float massOf(SCNParticleSystem* system)
{
	return system.particleMass > 0 ? static_cast<float>(system.particleMass) : 1.0f;
}

NSArray<SCNParticleProperty>* gatheredProperties()
{
	return @[SCNParticlePropertyPosition, SCNParticlePropertyVelocity];
}

void unbind(SCNParticleSystem* system)
{
	if (std::shared_ptr<InteractionField> previous = attachedField(system, &kBoundFieldKey)) {
		previous->removeSource((__bridge const void*)system);
		attachField(system, &kBoundFieldKey, nullptr);
		[system removeModifiersOfStage:SCNParticleModifierStagePreDynamics];
	}
}

// The pre-dynamics stage belongs to the field: SceneKit runs every modifier of a step before it
// evaluates any field, so the sources are current when the field is queried.
void bind(SCNParticleSystem* system, std::shared_ptr<InteractionField> field)
{
	unbind(system);
	attachField(system, &kBoundFieldKey, field);
	// The slot is taken now, so the sources concatenate in bind order whatever order SceneKit
	// runs the modifiers in.
	field->addSource((__bridge const void*)system);
	system.affectedByPhysicsFields = YES;
	auto gather = std::make_shared<Gather>();
	__weak SCNParticleSystem* weakSystem = system;
	// `field` is a value, so the block holds its own reference to the state.
	[system addModifierForProperties:gatheredProperties()
	                         atStage:SCNParticleModifierStagePreDynamics
	                       withBlock:^(void** data, size_t* stride, NSInteger start, NSInteger end, float) {
		SCNParticleSystem* strongSystem = weakSystem;
		if (strongSystem == nil || end < start) {
			return;
		}
		gather->read(data, stride, start, end);
		field->setSources((__bridge const void*)strongSystem, gather->positions, gather->velocities,
		                  massOf(strongSystem), static_cast<float>(strongSystem.particleCharge));
	}];
}

void bindTree(SCNNode* node, const std::shared_ptr<InteractionField>& field, std::size_t& bound)
{
	for (SCNParticleSystem* system in node.particleSystems) {
		if (objc_getAssociatedObject(system, &kOwnInteractionKey) != nil) {
			continue;
		}
		bind(system, field);
		++bound;
	}
	for (SCNNode* child in node.childNodes) {
		bindTree(child, field, bound);
	}
}

}  // namespace

std::size_t installSceneKitInteractionField(void* nodeHandle, const ParticleInteraction& interaction)
{
	SCNNode* node = (__bridge SCNNode*)nodeHandle;
	if (node == nil) {
		return 0;
	}
	auto state = std::make_shared<InteractionField>(interaction);
	SCNPhysicsField* field = [SCNPhysicsField customFieldWithEvaluationBlock:^SCNVector3(SCNVector3 position, SCNVector3 velocity, float mass, float charge, NSTimeInterval) {
		const Float3 a = state->accelerationAt({static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z)},
		                                       {static_cast<float>(velocity.x), static_cast<float>(velocity.y), static_cast<float>(velocity.z)},
		                                       mass, charge);
		return SCNVector3Make(a.x, a.y, a.z);
	}];
	attachField(field, &kFieldKey, state);
	node.physicsField = field;
	std::size_t bound = 0;
	bindTree(node, state, bound);
	return bound;
}

bool setSceneKitParticleInteraction(void* systemHandle, const std::optional<ParticleInteraction>& interaction)
{
	SCNParticleSystem* system = (__bridge SCNParticleSystem*)systemHandle;
	if (system == nil) {
		return false;
	}
	unbind(system);
	[system removeModifiersOfStage:SCNParticleModifierStagePreDynamics];
	const bool active = interaction && interaction->enabled && interaction->kind != InteractionKind::None;
	if (!active) {
		objc_setAssociatedObject(system, &kOwnInteractionKey, nil, OBJC_ASSOCIATION_COPY_NONATOMIC);
		return false;
	}
	struct Own {
		ParticleInteraction interaction;
		ParticleInteractionStep step;
		Gather gather;
	};
	auto own = std::make_shared<Own>(Own{*interaction, {}, {}});
	objc_setAssociatedObject(system, &kOwnInteractionKey, ^{
		(void)own;
	}, OBJC_ASSOCIATION_COPY_NONATOMIC);
	__weak SCNParticleSystem* weakSystem = system;
	[system addModifierForProperties:gatheredProperties()
	                         atStage:SCNParticleModifierStagePreDynamics
	                       withBlock:^(void** data, size_t* stride, NSInteger start, NSInteger end, float deltaTime) {
		SCNParticleSystem* strongSystem = weakSystem;
		if (strongSystem == nil || end - start < 2) {
			return;
		}
		own->gather.read(data, stride, start, end);
		own->step.apply(own->interaction, massOf(strongSystem), static_cast<float>(strongSystem.particleCharge), deltaTime,
		                own->gather.positions, own->gather.velocities);
		for (std::size_t i = 0; i < own->gather.velocities.size(); ++i) {
			auto* v = reinterpret_cast<float*>(static_cast<char*>(data[1]) + stride[1] * (static_cast<std::size_t>(start) + i));
			v[0] = own->gather.velocities[i].x;
			v[1] = own->gather.velocities[i].y;
			v[2] = own->gather.velocities[i].z;
		}
	}];
	return true;
}

std::shared_ptr<InteractionField> sceneKitInteractionFieldState(void* fieldHandle)
{
	SCNPhysicsField* field = (__bridge SCNPhysicsField*)fieldHandle;
	return field != nil ? attachedField(field, &kFieldKey) : nullptr;
}

OFXGRIP_NAMESPACE_END
