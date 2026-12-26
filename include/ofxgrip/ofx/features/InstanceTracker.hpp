// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceTracker.hpp
	@brief A process-wide registry of live effect instances, and the feature that registers an
	       instance for its lifetime.

	Introduced in OfxGrip 0.5.0. The registry holds pointers it does not own. An entry is removed when
	the instance ends. OpenFX gives an instance no position on a timeline, so the registry cannot
	answer which instances are neighbors.
*/
#pragma once

#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The live instances of this binary by key. Any thread may call it. */
class InstanceRegistry {
public:
	static InstanceRegistry& shared();

	/*! An instance is listed once per key. An empty key and a null instance are ignored. */
	void add(std::string_view key, ImageEffect* instance);
	void remove(std::string_view key, ImageEffect* instance);
	/*! The live instances under a key, in the order they were added. Never hold the result across a
	    call to the host: an instance may end meanwhile. */
	std::vector<ImageEffect*> instances(std::string_view key) const;
	std::size_t count(std::string_view key) const;
	/*! The number of keys with live instances. */
	std::size_t keyCount() const;

private:
	mutable std::mutex mutex_;
	std::map<std::string, std::vector<ImageEffect*>, std::less<>> table_;
};

class InstanceTracker : public Component {
public:
	static constexpr int kPriority = kPriorityFirst;

	/*! `key` groups the instances. Without one they are grouped by the plug-in identifier. */
	explicit InstanceTracker(std::string key = {}) : key_(std::move(key)) {}
	~InstanceTracker() override { unregister(); }

	int priority() const noexcept override { return kPriority; }
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;

	const std::string& key() const noexcept { return key_; }
	/*! The former name of `key`. */
	const std::string& uuid() const noexcept { return key_; }
	/*! The live instances under the same key, this one included. `Effect::from` gives the `Effect`
	    of one that a manifest describes. */
	std::vector<ImageEffect*> siblings() const { return InstanceRegistry::shared().instances(key_); }
	std::size_t siblingCount() const { return InstanceRegistry::shared().count(key_); }

private:
	void unregister() noexcept;
	std::string key_;
	ImageEffect* registered_{nullptr};
};

OFXGRIP_NAMESPACE_END
