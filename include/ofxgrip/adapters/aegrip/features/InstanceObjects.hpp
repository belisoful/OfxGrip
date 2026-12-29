// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceObjects.hpp
	@brief Objects of an author's own types, one of each type for an applied effect.

	Introduced in OfxGrip 0.5.0. An effect object is one for all applied effects and is constant while they
	run. What a single one needs between two actions belongs here: a cache, a worker, a model of a scene.
	It never reaches the project, so a hook has to be able to make it again. The objects are shared by the
	renders of an effect, and guard themselves.

		void setup(EffectDescriptor& d) override { objects_ = &d.add<InstanceObjects>(); }
		...
		const std::shared_ptr<Emitter> emitter = objects_->of<Emitter>(frame.snapshot().instanceId());
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/adapters/aegrip/features/PerInstance.hpp>

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! At most one object of each type. Safe on several threads at once. */
class ObjectSet {
public:
	/*! The object of a type. The first use makes it, with no lock held. */
	template <typename T>
	std::shared_ptr<T> of(const std::function<std::shared_ptr<T>()>& make)
	{
		if (std::shared_ptr<T> found = find<T>()) {
			return found;
		}
		std::shared_ptr<void> made = make();
		const std::lock_guard lock(mutex_);
		std::shared_ptr<void>& place = objects_[typeKey<T>()];
		if (place == nullptr) {
			place.swap(made);
		}
		return std::static_pointer_cast<T>(place);
	}
	/*! The object of a type, or null. */
	template <typename T>
	std::shared_ptr<T> find() const
	{
		const std::lock_guard lock(mutex_);
		const auto found = objects_.find(typeKey<T>());
		return found == objects_.end() ? nullptr : std::static_pointer_cast<T>(found->second);
	}

private:
	mutable std::mutex mutex_;
	std::map<TypeKey, std::shared_ptr<void>> objects_;
};

/*! The feature. */
class InstanceObjects final : public EffectFeature {
public:
	static constexpr int kPriority = kPriorityFirst;

	int priority() const noexcept override { return kPriority; }
	void teardown() override { sets_.clear(); }
	Error sequenceCreated(Instance& instance) const override { return started(instance); }
	Error sequenceRestored(Instance& instance) const override { return started(instance); }
	/*! The objects end after the effect's own hook, with the last effect that has the identifier. */
	void sequenceDestroyed(const Instance& instance) const override { sets_.ended(instance.id()); }
	void sequenceRenamed(const std::string& from, const Instance& instance) const override { sets_.renamed(from, instance.id()); }

	/*! The object of a type that belongs to an instance. */
	template <typename T>
	std::shared_ptr<T> of(const std::string& instanceId, const std::function<std::shared_ptr<T>()>& make = [] { return std::make_shared<T>(); }) const
	{
		return sets_.of(instanceId)->template of<T>(make);
	}
	/*! Every type's objects of an instance. */
	std::shared_ptr<ObjectSet> all(const std::string& instanceId) const { return sets_.of(instanceId); }

private:
	Error started(const Instance& instance) const
	{
		sets_.started(instance.id());
		return Error::none();
	}
	mutable PerInstance<ObjectSet> sets_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
