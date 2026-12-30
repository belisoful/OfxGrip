// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An effect that changes its members in `render`, on a host that keeps the declared thread safety
// and on one that does not.
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/effect/EffectLock.hpp>
#include <ofxgrip/ofx/effect/Registration.hpp>

#include "ofxImageEffect.h"

#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

constexpr auto kPatience = std::chrono::seconds(20);

/*! Lets nobody through until `count` threads wait. */
class Meeting {
public:
	explicit Meeting(int count) : missing_(count) {}
	bool wait()
	{
		std::unique_lock<std::mutex> lock(mutex_);
		if (--missing_ <= 0) {
			all_.notify_all();
			return true;
		}
		return all_.wait_for(lock, kPatience, [&] { return missing_ <= 0; });
	}

private:
	std::mutex mutex_;
	std::condition_variable all_;
	int missing_;
};

/*! What the running test asks of the effect. */
struct Plan {
	ThreadSafety safety{ThreadSafety::InstanceSafe};
	bool hostFrameThreading{true};
	std::function<void()> inside;  /*!< Runs in `render`. */
};
Plan& plan()
{
	static Plan current;
	return current;
}

/*! Keeps its working values in members, as an effect written for one render at a time does. */
class Scratch final : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) override
	{
		effect.label = "Scratch";
		effect.threadSafety = plan().safety;
		effect.hostFrameThreading = plan().hostFrameThreading;
	}
	void describeInContext(ContextDescriptor& context) override { offset_ = context.params().addDouble("offset").defaultValue(0); }
	Error changed(const InstanceChangedArgs&) override
	{
		const auto lock = lockMembers();
		++changes_;
		return Error::none();
	}
	Error render(RenderFrame& frame) override
	{
		if (plan().safety == ThreadSafety::FullySafe) {
			if (plan().inside) {
				plan().inside();
			}
			return Error::none();
		}
		const int changes = changes_;
		row_.assign(static_cast<std::size_t>(frame.args.renderWindow.width()), 0.0f);
		if (plan().inside) {
			plan().inside();
		}
		for (int y = frame.args.renderWindow.y1; y < frame.args.renderWindow.y2; ++y) {
			for (std::size_t x = 0; x < row_.size(); ++x) {
				row_[x] = static_cast<float>(offset_.in(frame.snapshot)) + static_cast<float>(y);
			}
			for (std::size_t x = 0; x < row_.size(); ++x) {
				writeComponent(frame.output.pixel(frame.args.renderWindow.x1 + static_cast<int>(x), y), frame.output.desc.depth, 0, row_[x]);
			}
		}
		return changes == changes_ ? Error::none() : Error::make(ErrorCode::Unsupported, "A member changed during the render");
	}

private:
	DoubleParam offset_;
	std::vector<float> row_;
	int changes_{0};
};

class EffectLockTest : public ::testing::Test {
protected:
	void start(ThreadSafety safety, bool hostKeepsPromise, bool hostFrameThreading = true)
	{
		plan() = {safety, hostFrameThreading, {}};
		PluginRegistry::instance().clear();
		EffectRegistration registration;
		registration.identifier = "com.belisoful.ofxgrip.test.scratch";
		const int index = registerEffect<Scratch>(std::move(registration));
		ASSERT_GE(index, 0);
		HostOptions options;
		options.ignoresThreadSafety = !hostKeepsPromise;
		host_ = std::make_unique<MiniHost>(options);
		ASSERT_EQ(host_->load(PluginRegistry::instance().plugin(index)), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		first_ = make();
		second_ = make();
	}
	std::unique_ptr<Instance> make()
	{
		Project project;
		project.width = 32;
		project.height = 32;
		std::unique_ptr<Instance> made = host_->createInstance(kOfxImageEffectContextFilter, project);
		if (made) {
			made->setInput("Source", makeRampImage(32, 32, BitDepth::Float));
		}
		return made;
	}
	static RenderResult tiled(Instance& instance, unsigned threads = 8, int tileSize = 4)
	{
		RenderRequest request;
		request.tileSize = tileSize;
		request.threads = threads;
		return instance.render(request);
	}
	static bool drawnRight(const RenderResult& result)
	{
		for (int y = 0; y < 32; ++y) {
			for (int x = 0; x < 32; ++x) {
				if (readComponent(result.image.view().pixel(x, y), BitDepth::Float, 0) != static_cast<float>(y)) {
					return false;
				}
			}
		}
		return result.ok();
	}
	void TearDown() override
	{
		plan().inside = {};
		first_.reset();
		second_.reset();
		if (host_) {
			host_->unload();
		}
		host_.reset();
		PluginRegistry::instance().clear();
	}

	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> first_;
	std::unique_ptr<Instance> second_;
};

}  // namespace

TEST_F(EffectLockTest, AnInstanceSafeEffectChangesMembersOnAHostThatIgnoresTheSetting)
{
	start(ThreadSafety::InstanceSafe, false);
	for (int i = 0; i < 8; ++i) {
		EXPECT_TRUE(drawnRight(tiled(*first_)));
	}
}

TEST_F(EffectLockTest, TwoInstancesOfAnInstanceSafeEffectRenderAtOnce)
{
	start(ThreadSafety::InstanceSafe, false);
	Meeting both(2);
	std::atomic<bool> met{true};
	std::atomic<int> calls{0};
	plan().inside = [&] {
		if (calls++ < 2 && !both.wait()) {
			met = false;
		}
	};
	auto other = std::async(std::launch::async, [&] { return tiled(*second_, 1); });
	EXPECT_TRUE(drawnRight(tiled(*first_, 1)));
	EXPECT_TRUE(drawnRight(other.get()));
	EXPECT_TRUE(met);
}

TEST_F(EffectLockTest, AnUnsafeEffectRendersOneFrameAtATimeInAllItsInstances)
{
	start(ThreadSafety::Unsafe, false);
	std::atomic<int> inside{0};
	std::atomic<bool> alone{true};
	plan().inside = [&] {
		if (++inside != 1) {
			alone = false;
		}
		std::this_thread::yield();
		--inside;
	};
	auto other = std::async(std::launch::async, [&] { return tiled(*second_); });
	EXPECT_TRUE(drawnRight(tiled(*first_)));
	EXPECT_TRUE(drawnRight(other.get()));
	EXPECT_TRUE(alone);
}

TEST_F(EffectLockTest, AFullySafeEffectRendersOnEveryThreadOfTheHost)
{
	start(ThreadSafety::FullySafe, true);
	Meeting four(4);
	std::atomic<bool> met{true};
	std::atomic<int> calls{0};
	plan().inside = [&] {
		if (calls++ < 4 && !four.wait()) {
			met = false;
		}
	};
	EXPECT_TRUE(tiled(*first_, 4).ok());
	EXPECT_TRUE(met);
	EXPECT_EQ(first_->peakRenders(), 4);
}

TEST_F(EffectLockTest, AChangeWaitsForTheRenderThatReadsTheMember)
{
	start(ThreadSafety::InstanceSafe, false);
	std::promise<void> rendering;
	std::atomic<bool> announced{false};
	plan().inside = [&] {
		if (!announced.exchange(true)) {
			rendering.set_value();
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
	};
	auto render = std::async(std::launch::async, [&] { return tiled(*first_, 1); });
	rendering.get_future().wait();
	EXPECT_EQ(first_->instanceChanged("offset"), kOfxStatOK);
	EXPECT_TRUE(render.get().ok());
}

TEST_F(EffectLockTest, AnUnsafeEffectWaitsForAHostThatRendersAnotherInstanceForItsInput)
{
	start(ThreadSafety::Unsafe, false);
	// Each tile of the first instance asks for a frame of the second, so whole frames keep it short.
	first_->setInputSource("Source", [&](Time) {
		auto upstream = std::async(std::launch::async, [&] { return tiled(*second_, 1, 0); });
		return std::make_shared<const ImageBuffer>(upstream.get().image);
	});
	auto render = std::async(std::launch::async, [&] { return tiled(*first_, 1, 0); });
	if (render.wait_for(kPatience) != std::future_status::ready) {
		// The two threads wait for each other and never end.
		std::fputs("The render waits for the render it asked for\n", stderr);
		std::abort();
	}
	EXPECT_TRUE(render.get().ok());
}

TEST_F(EffectLockTest, AHostThatKeepsThePromiseNeverSendsTwoRendersOfAnInstance)
{
	start(ThreadSafety::InstanceSafe, true);
	auto other = std::async(std::launch::async, [&] { return tiled(*first_); });
	EXPECT_TRUE(drawnRight(tiled(*first_)));
	EXPECT_TRUE(drawnRight(other.get()));
	EXPECT_EQ(first_->peakRenders(), 1);
}

TEST_F(EffectLockTest, AHostThatKeepsThePromiseNeverSendsTwoRendersOfAnUnsafePlugin)
{
	start(ThreadSafety::Unsafe, true);
	auto other = std::async(std::launch::async, [&] { return tiled(*second_); });
	EXPECT_TRUE(drawnRight(tiled(*first_)));
	EXPECT_TRUE(drawnRight(other.get()));
	EXPECT_EQ(host_->peakRenders(), 1);
}

TEST_F(EffectLockTest, AFrameStaysOnOneThreadForAnEffectThatThreadsItself)
{
	start(ThreadSafety::FullySafe, true, false);
	EXPECT_TRUE(tiled(*first_).ok());
	EXPECT_EQ(first_->peakRenders(), 1);
}

// ---- the lock alone ------------------------------------------------------------------------------

TEST(EffectLock, HoldsNothingForAFullySafeRender)
{
	EffectLock lock;
	lock.configure(ThreadSafety::FullySafe, std::make_shared<std::recursive_mutex>());
	EXPECT_FALSE(lock.holdForRender());
	EXPECT_TRUE(lock.hold());
	lock.configure(ThreadSafety::InstanceSafe, nullptr);
	EXPECT_TRUE(lock.holdForRender());
}

TEST(EffectLock, AHoldMovesWithItsOwner)
{
	const auto plugin = std::make_shared<std::recursive_mutex>();
	EffectLock lock;
	lock.configure(ThreadSafety::Unsafe, plugin);
	const auto freeElsewhere = [&] {
		return std::async(std::launch::async, [&] {
			const bool taken = plugin->try_lock();
			if (taken) {
				plugin->unlock();
			}
			return taken;
		}).get();
	};
	EffectLock::Hold held;
	held = lock.hold();
	const EffectLock::Hold moved(std::move(held));
	EXPECT_FALSE(freeElsewhere());
	{
		const EffectLock::Hold again = lock.hold();
		const EffectLock::HostCall call(lock);
		EXPECT_TRUE(freeElsewhere());
	}
	EXPECT_FALSE(freeElsewhere());
	std::async(std::launch::async, [&] {
		const EffectLock::HostCall call(lock);
	}).get();
	EXPECT_FALSE(freeElsewhere());
}
