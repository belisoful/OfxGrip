// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  LiveInstances.hpp
	@brief The live instances of one plug-in by parameter set, which is all the interpolation entry
	       of a custom parameter names.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include "ofxParam.h"

#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

template <typename Effect>
class LiveInstances {
public:
	/*! Keeps an instance alive while the calling thread uses it. No lock is held meanwhile, because
	    an effect that reads a parameter can bring the host back into the entry. */
	class Use {
	public:
		Use(LiveInstances& owner, OfxParamSetHandle set) : owner_(owner)
		{
			std::lock_guard<std::mutex> lock(owner_.mutex_);
			const auto it = owner_.effects_.find(set);
			if (it != owner_.effects_.end()) {
				owner_.uses_.emplace_back(it->second, std::this_thread::get_id());
				effect_ = it->second;
			}
		}
		~Use()
		{
			if (effect_ == nullptr) {
				return;
			}
			{
				std::lock_guard<std::mutex> lock(owner_.mutex_);
				owner_.uses_.erase(std::find(owner_.uses_.begin(), owner_.uses_.end(), std::pair(effect_, std::this_thread::get_id())));
			}
			owner_.ended_.notify_all();
		}
		Use(const Use&) = delete;
		Use& operator=(const Use&) = delete;
		/*! Null for a parameter set of no live instance. */
		Effect* effect() const noexcept { return effect_; }

	private:
		LiveInstances& owner_;
		Effect* effect_{nullptr};
	};

	void add(OfxParamSetHandle set, Effect* effect)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		effects_[set] = effect;
	}
	/*! The first instance `matches` accepts, or null. The caller is in an action of the instance. */
	template <typename Matches>
	Effect* find(const Matches& matches)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const auto it = std::find_if(effects_.begin(), effects_.end(), [&](const auto& entry) { return matches(*entry.second); });
		return it != effects_.end() ? it->second : nullptr;
	}
	/*! Forgets an instance and waits for the other threads that use it. */
	void remove(Effect* effect)
	{
		std::unique_lock<std::mutex> lock(mutex_);
		std::erase_if(effects_, [&](const auto& entry) { return entry.second == effect; });
		ended_.wait(lock, [&] {
			return std::none_of(uses_.begin(), uses_.end(), [&](const auto& use) { return use.first == effect && use.second != std::this_thread::get_id(); });
		});
	}

private:
	std::mutex mutex_;
	std::condition_variable ended_;
	std::map<OfxParamSetHandle, Effect*> effects_;
	std::vector<std::pair<Effect*, std::thread::id>> uses_;
};

OFXGRIP_NAMESPACE_END
