// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/HostThreading.hpp>

#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace {

thread_local bool t_spawned = false;

/*! Work on several threads. A thread keeps the caller's phase. The first exception is kept for the
    calling thread, because one that leaves a worker ends the process. */
class SharedWork {
public:
	explicit SharedWork(const std::function<void(unsigned, unsigned)>& work) : work_(work) {}
	void run(unsigned index, unsigned count) noexcept
	{
		if (failed_.load()) {
			return;
		}
		const HostInstance::PhaseScope scope(phase_);
		try {
			work_(index, count);
		} catch (...) {
			std::lock_guard<std::mutex> lock(mutex_);
			if (!failure_) {
				failure_ = std::current_exception();
			}
			failed_ = true;
		}
	}
	void rethrow() const
	{
		if (failure_) {
			std::rethrow_exception(failure_);
		}
	}

private:
	const std::function<void(unsigned, unsigned)>& work_;
	const Phase phase_{HostInstance::threadPhase()};
	std::atomic<bool> failed_{false};
	std::mutex mutex_;
	std::exception_ptr failure_;
};

}  // namespace

bool HostThreading::useHostSuite() const
{
	const Suites& s = suites_;
	return s.multiThread != nullptr && s.multiThread->multiThread != nullptr && !profile_.has(Quirk::ThreadSuiteDummy) && !profile_.has(Quirk::NullThreadSuite);
}

unsigned HostThreading::cpuCount()
{
	const Suites& s = suites_;
	if (useHostSuite() && s.multiThread->multiThreadNumCPUs != nullptr) {
		unsigned n = 0;
		if (s.multiThread->multiThreadNumCPUs(&n) == kOfxStatOK && n > 0) {
			return n;
		}
	}
	const unsigned hw = std::thread::hardware_concurrency();
	return hw == 0 ? 1 : hw;
}

Error HostThreading::parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work)
{
	if (count == 0) {
		return Error::none();
	}
	if (count == 1) {
		work(0, 1);
		return Error::none();
	}
	SharedWork shared(work);
	if (useHostSuite()) {
		const OfxStatus status = suites_.multiThread->multiThread(
		    [](unsigned int index, unsigned int total, void* arg) {
			    static_cast<SharedWork*>(arg)->run(index, total);
		    },
		    count, &shared);
		shared.rethrow();
		if (status == kOfxStatOK) {
			return Error::none();
		}
		// A failing host suite falls through to the plug-in's own pool.
	}
	const unsigned workers = std::min(count, cpuCount());
	std::atomic<unsigned> next{0};
	std::vector<std::thread> pool;
	pool.reserve(workers);
	auto loop = [&]() {
		t_spawned = true;
		for (unsigned i = next.fetch_add(1); i < count; i = next.fetch_add(1)) {
			shared.run(i, count);
		}
		t_spawned = false;
	};
	for (unsigned w = 1; w < workers; ++w) {
		try {
			pool.emplace_back(loop);
		} catch (const std::system_error&) {
			// The threads that did start take the work.
			break;
		}
	}
	loop();
	for (std::thread& t : pool) {
		t.join();
	}
	shared.rethrow();
	return Error::none();
}

bool HostThreading::isSpawnedThread()
{
	const Suites& s = suites_;
	if (useHostSuite() && s.multiThread->multiThreadIsSpawnedThread != nullptr) {
		return s.multiThread->multiThreadIsSpawnedThread() != 0;
	}
	return t_spawned;
}

OFXGRIP_NAMESPACE_END
