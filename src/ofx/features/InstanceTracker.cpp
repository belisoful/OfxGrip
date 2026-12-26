// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/InstanceTracker.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

InstanceRegistry& InstanceRegistry::shared()
{
	static InstanceRegistry registry;
	return registry;
}

void InstanceRegistry::add(std::string_view key, ImageEffect* instance)
{
	if (instance == nullptr || key.empty()) {
		return;
	}
	std::lock_guard<std::mutex> lock(mutex_);
	std::vector<ImageEffect*>& list = table_[std::string(key)];
	if (std::find(list.begin(), list.end(), instance) == list.end()) {
		list.push_back(instance);
	}
}

void InstanceRegistry::remove(std::string_view key, ImageEffect* instance)
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto it = table_.find(key);
	if (it == table_.end()) {
		return;
	}
	std::erase(it->second, instance);
	if (it->second.empty()) {
		table_.erase(it);
	}
}

std::vector<ImageEffect*> InstanceRegistry::instances(std::string_view key) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto it = table_.find(key);
	return it == table_.end() ? std::vector<ImageEffect*>{} : it->second;
}

std::size_t InstanceRegistry::count(std::string_view key) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto it = table_.find(key);
	return it == table_.end() ? 0 : it->second.size();
}

std::size_t InstanceRegistry::keyCount() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return table_.size();
}

Error InstanceTracker::created(ImageEffect& effect)
{
	if (key_.empty()) {
		key_ = effect.host().pluginId();
	}
	registered_ = &effect;
	InstanceRegistry::shared().add(key_, registered_);
	return Error::none();
}

void InstanceTracker::destroyed(ImageEffect&) noexcept
{
	unregister();
}

void InstanceTracker::unregister() noexcept
{
	if (registered_ != nullptr) {
		InstanceRegistry::shared().remove(key_, registered_);
		registered_ = nullptr;
	}
}

OFXGRIP_NAMESPACE_END
