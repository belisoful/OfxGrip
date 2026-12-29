// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  AppliedComponents.hpp
	@brief Finds what belongs to an applied effect by the identifier an author's code has.

	A feature exists once per effect, and OfxGrip makes a component for each applied one. Such a component
	owns an object and lists it here. The object is shared, because a duplicate has its source's identifier
	until its first change: a render of the duplicate can hold the source's object while the source ends.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The identifiers one applied effect has had. A render that began before a duplicate took its own
    identifier still asks with the former one. Safe on several threads. */
class InstanceIds {
public:
	void take(std::string id)
	{
		const std::lock_guard lock(mutex_);
		if (ids_.empty() || ids_.back() != id) {
			ids_.push_back(std::move(id));
		}
	}
	std::string current() const
	{
		const std::lock_guard lock(mutex_);
		return ids_.empty() ? std::string() : ids_.back();
	}
	bool had(const std::string& id) const
	{
		const std::lock_guard lock(mutex_);
		return std::find(ids_.begin(), ids_.end(), id) != ids_.end();
	}

private:
	mutable std::mutex mutex_;
	std::vector<std::string> ids_;
};

/*! The objects of the applied effects. Safe on several threads. */
template <typename T>
class AppliedComponents {
public:
	void add(std::shared_ptr<const InstanceIds> ids, std::shared_ptr<T> object)
	{
		const std::lock_guard lock(mutex_);
		applied_.emplace_back(std::move(ids), std::move(object));
	}
	void remove(const std::shared_ptr<T>& object)
	{
		const std::lock_guard lock(mutex_);
		std::erase_if(applied_, [&](const Entry& entry) { return entry.second == object; });
	}
	/*! The object of the effect that has the identifier, or else of one that had it. Null without either. */
	std::shared_ptr<T> find(const std::string& id) const
	{
		const std::lock_guard lock(mutex_);
		std::shared_ptr<T> former;
		for (const Entry& entry : applied_) {
			if (entry.first->current() == id) {
				return entry.second;
			}
			if (former == nullptr && entry.first->had(id)) {
				former = entry.second;
			}
		}
		return former;
	}
	/*! The object of exactly one applied effect, or null. */
	std::shared_ptr<T> of(const std::shared_ptr<const InstanceIds>& ids) const
	{
		const std::lock_guard lock(mutex_);
		const auto found = std::find_if(applied_.begin(), applied_.end(), [&](const Entry& entry) { return entry.first == ids; });
		return found == applied_.end() ? nullptr : found->second;
	}

private:
	using Entry = std::pair<std::shared_ptr<const InstanceIds>, std::shared_ptr<T>>;
	mutable std::mutex mutex_;
	std::vector<Entry> applied_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
