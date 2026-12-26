// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectLock.hpp
	@brief Keeps the promise of `EffectDescriptor::threadSafety` on a host that breaks it.

	Introduced in OfxGrip 0.5.0. A render of an effect that is not fully safe holds the lock, so
	the effect can change its members in `render`. A host that keeps the promise never waits for it.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

/*! The lock of one instance. An `Unsafe` effect also takes a lock that all instances of the
    plug-in share. A thread that holds the lock may take it again. */
class EffectLock {
public:
	EffectLock() = default;
	EffectLock(const EffectLock&) = delete;
	EffectLock& operator=(const EffectLock&) = delete;

	/*! Runs before the instance's first action. `plugin` is the lock the instances share. */
	void configure(ThreadSafety safety, std::shared_ptr<std::recursive_mutex> plugin);

	/*! Holds the lock until it is destroyed, on the thread that took it. */
	class Hold {
	public:
		Hold() = default;
		explicit Hold(EffectLock& lock) : lock_(&lock) { lock.lock(); }
		~Hold()
		{
			if (lock_ != nullptr) {
				lock_->unlock();
			}
		}
		Hold(Hold&& other) noexcept : lock_(std::exchange(other.lock_, nullptr)) {}
		Hold& operator=(Hold&& other) noexcept
		{
			std::swap(lock_, other.lock_);
			return *this;
		}
		explicit operator bool() const noexcept { return lock_ != nullptr; }

	private:
		EffectLock* lock_{nullptr};
	};
	/*! The lock, whatever the effect declares. */
	Hold hold() { return Hold(*this); }
	/*! The lock for a render. It holds nothing for a `FullySafe` effect. */
	Hold holdForRender() { return safety_ == ThreadSafety::FullySafe ? Hold() : hold(); }

	/*! Gives the plug-in's lock back while the calling thread waits for the host.
	    @discussion A host may render another instance of the plug-in, on another thread, to answer
	    an image request. That render would wait for the caller and the caller for it. The
	    instance's own lock stays held. It does nothing on a thread that does not hold the lock. */
	class HostCall {
	public:
		explicit HostCall(EffectLock& lock);
		~HostCall();
		HostCall(const HostCall&) = delete;
		HostCall& operator=(const HostCall&) = delete;

	private:
		EffectLock& lock_;
		unsigned released_{0};
	};

private:
	void lock();
	void unlock();
	ThreadSafety safety_{ThreadSafety::FullySafe};
	std::recursive_mutex instance_;
	std::shared_ptr<std::recursive_mutex> plugin_;
	std::atomic<std::thread::id> owner_{};
	/*! How often the owner holds the plug-in's lock through this object. Only the owner reads or writes it. */
	unsigned depth_{0};
};

OFXGRIP_NAMESPACE_END
