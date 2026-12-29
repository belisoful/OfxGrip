// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PerInstance.hpp
	@brief One object for each applied effect, for as long as the process holds the effect.

	Introduced in OfxGrip 0.5.0. A feature is one object for the process. What it needs for each applied
	effect, such as a window or a cache, it keeps here under the instance's identifier. The feature passes
	its sequence hooks on:

	- Two OpenFX instances can state one identifier. The object ends with the last of them.
	- A duplicate shares its source's identifier until the user's first change. `renamed` then leaves the
	  object with the source, and the duplicate gets a new one.
	- An effect from a project changes its identifier at the user's first change too. No other copy uses the
	  old one, so the object moves with it.

	The functions are safe on several threads at once. No lock is held while an object is made or ends.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Instance.hpp>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The objects. */
template <typename T>
class PerInstance {
public:
	using Make = std::function<std::shared_ptr<T>()>;
	/*! The most objects kept for identifiers no applied effect stated. The one used longest ago leaves
	    first. */
	static constexpr std::size_t kMostUnstated = 64;

	/*! An applied effect starts: `sequenceCreated` and `sequenceRestored`. */
	void started(const std::string& id)
	{
		const std::lock_guard lock(mutex_);
		++entries_[id].copies;
	}
	/*! An applied effect ends: `sequenceDestroyed`. Returns the object when it was the last one with the
	    identifier. */
	std::shared_ptr<T> ended(std::string_view id)
	{
		const std::lock_guard lock(mutex_);
		const auto found = entries_.find(id);
		if (found == entries_.end() || --found->second.copies > 0) {
			return nullptr;
		}
		std::shared_ptr<T> leaving = std::move(found->second.object);
		entries_.erase(found);
		return leaving;
	}
	/*! An applied effect has another identifier: `sequenceRenamed`. Returns whether the object moved with it.
	    The same identifier changes nothing. */
	bool renamed(std::string_view from, const std::string& to)
	{
		if (from == to) {
			return false;
		}
		const std::lock_guard lock(mutex_);
		const auto found = entries_.find(from);
		if (found == entries_.end()) {
			++entries_[to].copies;
			return false;
		}
		if (found->second.copies > 1) {
			--found->second.copies;
			++entries_[to].copies;
			return false;
		}
		Entry entry = std::move(found->second);
		entries_.erase(found);
		entry.copies = 1;
		entries_.insert_or_assign(to, std::move(entry));
		return true;
	}

	/*! The object, or null for none. */
	std::shared_ptr<T> find(std::string_view id) const
	{
		const std::lock_guard lock(mutex_);
		const auto found = entries_.find(id);
		return found == entries_.end() ? nullptr : found->second.object;
	}
	/*! The object. The first use makes it. Two threads can each make one, and one of the two stays. */
	std::shared_ptr<T> of(const std::string& id, const Make& make = [] { return std::make_shared<T>(); })
	{
		if (std::shared_ptr<T> found = use(id)) {
			return found;
		}
		std::shared_ptr<T> made = make();
		std::shared_ptr<T> leaving;
		const std::lock_guard lock(mutex_);
		Entry& entry = entries_[id];
		entry.used = ++clock_;
		if (entry.object == nullptr) {
			entry.object.swap(made);
		}
		std::shared_ptr<T> kept = entry.object;
		leaving = trimmed();
		return kept;
	}

	/*! The identifiers with a live effect, in their order. */
	std::vector<std::string> ids() const
	{
		const std::lock_guard lock(mutex_);
		std::vector<std::string> out;
		for (const auto& [id, entry] : entries_) {
			if (entry.copies > 0) {
				out.push_back(id);
			}
		}
		return out;
	}
	/*! Every object there is. */
	std::vector<std::shared_ptr<T>> all() const
	{
		const std::lock_guard lock(mutex_);
		std::vector<std::shared_ptr<T>> out;
		for (const auto& [id, entry] : entries_) {
			if (entry.object != nullptr) {
				out.push_back(entry.object);
			}
		}
		return out;
	}
	/*! Lets go of every object: `teardown`. */
	void clear()
	{
		std::map<std::string, Entry, std::less<>> leaving;
		const std::lock_guard lock(mutex_);
		leaving.swap(entries_);
	}

private:
	struct Entry {
		std::shared_ptr<T> object;
		int copies{0};
		std::uint64_t used{0};
	};
	std::shared_ptr<T> use(const std::string& id)
	{
		const std::lock_guard lock(mutex_);
		const auto found = entries_.find(id);
		if (found == entries_.end()) {
			return nullptr;
		}
		found->second.used = ++clock_;
		return found->second.object;
	}
	/*! Takes the oldest object out that no applied effect stated, when there are too many. */
	std::shared_ptr<T> trimmed()
	{
		const auto unstated = [](const auto& each) { return each.second.copies <= 0; };
		if (static_cast<std::size_t>(std::count_if(entries_.begin(), entries_.end(), unstated)) <= kMostUnstated) {
			return nullptr;
		}
		auto oldest = entries_.end();
		for (auto each = entries_.begin(); each != entries_.end(); ++each) {
			if (unstated(*each) && (oldest == entries_.end() || each->second.used < oldest->second.used)) {
				oldest = each;
			}
		}
		std::shared_ptr<T> leaving = std::move(oldest->second.object);
		entries_.erase(oldest);
		return leaving;
	}

	mutable std::mutex mutex_;
	std::map<std::string, Entry, std::less<>> entries_;
	std::uint64_t clock_{0};
};

OFXGRIP_AEGRIP_NAMESPACE_END
