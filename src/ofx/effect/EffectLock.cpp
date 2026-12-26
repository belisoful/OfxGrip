// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/EffectLock.hpp>

OFXGRIP_NAMESPACE_BEGIN

void EffectLock::configure(ThreadSafety safety, std::shared_ptr<std::recursive_mutex> plugin)
{
	safety_ = safety;
	plugin_ = safety == ThreadSafety::Unsafe ? std::move(plugin) : nullptr;
}

void EffectLock::lock()
{
	// The instance's lock comes first everywhere, so two threads never hold one each.
	instance_.lock();
	if (plugin_) {
		plugin_->lock();
	}
	++depth_;
	owner_ = std::this_thread::get_id();
}

void EffectLock::unlock()
{
	if (--depth_ == 0) {
		owner_ = std::thread::id();
	}
	if (plugin_) {
		plugin_->unlock();
	}
	instance_.unlock();
}

EffectLock::HostCall::HostCall(EffectLock& lock) : lock_(lock)
{
	if (!lock_.plugin_ || lock_.owner_ != std::this_thread::get_id()) {
		return;
	}
	for (released_ = 0; released_ < lock_.depth_; ++released_) {
		lock_.plugin_->unlock();
	}
}

EffectLock::HostCall::~HostCall()
{
	for (; released_ > 0; --released_) {
		lock_.plugin_->lock();
	}
}

OFXGRIP_NAMESPACE_END
