// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Windows tool window, over a host window that lies outside every screen.
#include "WinTestHost.hpp"

#include "../WindowThreadPump.hpp"

#include <WindowThread.hpp>

#include <ofxgrip/core/NativeWindow.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace ofxgrip;
using ofxgrip::testing::pumpWindowThreadUntil;

namespace {

class PlainContent final : public ViewContent {
public:
	void draw(DrawKit&) override {}
	void movedToWindow(bool inWindow) override { moves.push_back(inWindow); }
	std::vector<bool> moves;
};

class ToolWindowTest : public ::testing::Test {
protected:
	static HWND handleOf(const NativeWindow& window) { return static_cast<HWND>(window.parentView()); }
	static LONG_PTR style(HWND window) { return GetWindowLongPtrW(window, GWL_STYLE); }
	static SIZE inner(HWND window)
	{
		RECT r{};
		GetClientRect(window, &r);
		return {r.right, r.bottom};
	}
	/*! Tests that run at the same time in other processes have windows of the same class name. */
	static bool hasServiceWindow()
	{
		wchar_t name[64];
		swprintf_s(name, L"OfxGrip_%p_Service", static_cast<void*>(win::thisModule()));
		HWND window = nullptr;
		while ((window = FindWindowExW(HWND_MESSAGE, window, name, nullptr)) != nullptr) {
			DWORD process = 0;
			GetWindowThreadProcessId(window, &process);
			if (process == GetCurrentProcessId()) {
				return true;
			}
		}
		return false;
	}

	WinTestHost host;
};

}  // namespace

TEST_F(ToolWindowTest, TheHostsMainWindowOwnsTheToolWindow)
{
	const auto window = makeNativeWindow({"Curves \xC3\xA9", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	const HWND tool = handleOf(*window);
	EXPECT_EQ(GetWindow(tool, GW_OWNER), host.window());
	EXPECT_NE(GetWindowLongPtrW(tool, GWL_EXSTYLE) & WS_EX_TOOLWINDOW, 0);
	EXPECT_FALSE(IsWindowVisible(tool));
	wchar_t title[32]{};
	GetWindowTextW(tool, title, 32);
	EXPECT_EQ(std::wstring(title), L"Curves \u00E9");
	EXPECT_EQ(inner(tool).cx, 320);
	EXPECT_EQ(inner(tool).cy, 200);
}

TEST_F(ToolWindowTest, ShowingCentersItOverTheHostAndLeavesTheHostActive)
{
	const auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	const HWND active = GetActiveWindow();
	window->show();
	EXPECT_TRUE(IsWindowVisible(handleOf(*window)));
	EXPECT_EQ(GetActiveWindow(), active);
	RECT r{};
	GetWindowRect(handleOf(*window), &r);
	EXPECT_NEAR((r.left + r.right) / 2, -30000 + 400, 1);
	EXPECT_NEAR((r.top + r.bottom) / 2, -30000 + 300, 1);
}

TEST_F(ToolWindowTest, OnlyAWindowWithAMaximumResizes)
{
	const auto fixed = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(fixed, nullptr);
	EXPECT_EQ(style(handleOf(*fixed)) & WS_THICKFRAME, 0);

	const auto resizable = makeNativeWindow({"", {320, 200}, WindowSize{640, 100}}, nullptr);
	ASSERT_NE(resizable, nullptr);
	const HWND tool = handleOf(*resizable);
	EXPECT_NE(style(tool) & WS_THICKFRAME, 0);
	SetWindowPos(tool, nullptr, 0, 0, 4000, 4000, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	EXPECT_EQ(inner(tool).cx, 640);
	EXPECT_EQ(inner(tool).cy, 200);
	SetWindowPos(tool, nullptr, 0, 0, 10, 10, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	EXPECT_EQ(inner(tool).cx, 320);
	EXPECT_EQ(inner(tool).cy, 200);
}

TEST_F(ToolWindowTest, AnOpenWindowTakesOtherSizesFromItsUpperLeftCorner)
{
	const auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	const HWND tool = handleOf(*window);
	const auto content = std::make_shared<PlainContent>();
	window->setContent(makeContentView(content, {10, 10}));
	RECT first{};
	GetWindowRect(tool, &first);

	window->resize({480, 320}, std::nullopt);
	EXPECT_EQ(content->size(), (WindowSize{480, 320}));
	EXPECT_EQ(style(tool) & WS_THICKFRAME, 0);
	RECT second{};
	GetWindowRect(tool, &second);
	EXPECT_EQ(second.left, first.left);
	EXPECT_EQ(second.top, first.top);

	// The size already lies between the limits, then below them, then above them.
	window->resize({100, 100}, WindowSize{600, 400});
	EXPECT_NE(style(tool) & WS_THICKFRAME, 0);
	EXPECT_EQ(content->size(), (WindowSize{480, 320}));
	window->resize({500, 340}, WindowSize{600, 400});
	EXPECT_EQ(content->size(), (WindowSize{500, 340}));
	window->resize({200, 100}, WindowSize{300, 200});
	EXPECT_EQ(content->size(), (WindowSize{300, 200}));

	window->resize({320, 200}, std::nullopt);
	EXPECT_EQ(style(tool) & WS_THICKFRAME, 0);
	EXPECT_EQ(content->size(), (WindowSize{320, 200}));
}

TEST_F(ToolWindowTest, TheContentFillsTheWindowAndSwaps)
{
	const auto window = makeNativeWindow({"", {320, 200}, WindowSize{640, 400}}, nullptr);
	ASSERT_NE(window, nullptr);
	const auto first = std::make_shared<PlainContent>();
	const auto second = std::make_shared<PlainContent>();
	const NativeView firstView = makeContentView(first, {10, 10});
	const NativeView secondView = makeContentView(second, {10, 10});
	ASSERT_NE(firstView, nullptr);
	ASSERT_NE(secondView, nullptr);

	window->setContent(firstView);
	EXPECT_EQ(GetParent(static_cast<HWND>(firstView.get())), handleOf(*window));
	EXPECT_EQ(first->size(), (WindowSize{320, 200}));
	SetWindowPos(handleOf(*window), nullptr, 0, 0, 4000, 4000, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	EXPECT_EQ(first->size(), (WindowSize{640, 400}));

	window->setContent(secondView);
	EXPECT_EQ(second->size(), (WindowSize{640, 400}));
	window->setContent(nullptr);
	EXPECT_EQ(first->moves, (std::vector<bool>{true, false}));
	EXPECT_EQ(second->moves, (std::vector<bool>{true, false}));
	EXPECT_EQ(GetWindow(handleOf(*window), GW_CHILD), nullptr);
}

TEST_F(ToolWindowTest, TheViewOutlivesItsWindowAndEntersTheNextOne)
{
	const auto content = std::make_shared<PlainContent>();
	const NativeView view = makeContentView(content, {10, 10});
	auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	window->setContent(view);
	window.reset();
	ASSERT_TRUE(IsWindow(static_cast<HWND>(view.get())));
	window = makeNativeWindow({"", {300, 100}, std::nullopt}, nullptr);
	window->setContent(view);
	EXPECT_EQ(content->size(), (WindowSize{300, 100}));
	EXPECT_EQ(content->moves, (std::vector<bool>{true, false, true}));
}

TEST_F(ToolWindowTest, TheUsersCloseRunsTheHandlerOnceAndMayDestroyTheWindow)
{
	int closed = 0;
	std::unique_ptr<NativeWindow> window;
	window = makeNativeWindow({"", {320, 200}, std::nullopt}, [&] {
		++closed;
		window.reset();
	});
	ASSERT_NE(window, nullptr);
	const HWND tool = handleOf(*window);
	SendMessageW(tool, WM_CLOSE, 0, 0);
	EXPECT_EQ(closed, 1);
	EXPECT_EQ(window, nullptr);
	EXPECT_FALSE(IsWindow(tool));
}

TEST_F(ToolWindowTest, AWindowTheUserClosedTakesNoMoreCalls)
{
	const auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	SendMessageW(handleOf(*window), WM_CLOSE, 0, 0);
	EXPECT_EQ(window->parentView(), nullptr);
	window->show();
	window->setContent(makeContentView(std::make_shared<PlainContent>(), {10, 10}));
}

TEST_F(ToolWindowTest, TheEndOfTheHostsWindowClosesTheToolWindowAndKeepsTheView)
{
	int closed = 0;
	auto other = std::make_unique<WinTestHost>();
	ShowWindow(host.window(), SW_HIDE);
	const auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, [&] { ++closed; });
	ASSERT_NE(window, nullptr);
	const NativeView view = makeContentView(std::make_shared<PlainContent>(), {10, 10});
	window->setContent(view);
	other.reset();
	EXPECT_EQ(closed, 1);
	EXPECT_EQ(window->parentView(), nullptr);
	EXPECT_TRUE(IsWindow(static_cast<HWND>(view.get())));
}

TEST_F(ToolWindowTest, DestroyingTheWindowNeverRunsTheHandler)
{
	int closed = 0;
	auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, [&] { ++closed; });
	ASSERT_NE(window, nullptr);
	const HWND tool = handleOf(*window);
	window.reset();
	EXPECT_FALSE(IsWindow(tool));
	EXPECT_EQ(closed, 0);
}

TEST_F(ToolWindowTest, AnotherThreadMayDestroyTheWindow)
{
	int closed = 0;
	auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, [&] { ++closed; });
	ASSERT_NE(window, nullptr);
	const HWND tool = handleOf(*window);
	std::thread([&] { window.reset(); }).join();
	EXPECT_TRUE(IsWindow(tool));
	SendMessageW(tool, WM_CLOSE, 0, 0);
	WinTestHost::runMessages();
	EXPECT_FALSE(IsWindow(tool));
	EXPECT_EQ(closed, 0);
}

TEST_F(ToolWindowTest, NoWindowOpensOffTheWindowThreadOrWithoutAHostWindow)
{
	std::unique_ptr<NativeWindow> window;
	bool onThread = true;
	std::thread([&] {
		onThread = isWindowThread();
		window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	}).join();
	EXPECT_FALSE(onThread);
	EXPECT_EQ(window, nullptr);
	ShowWindow(host.window(), SW_HIDE);
	EXPECT_EQ(makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr), nullptr);
}

TEST_F(ToolWindowTest, TheHostsMainWindowAndTheFirstThreadAgreeHere)
{
	EXPECT_EQ(win::hostMainWindow(), host.window());
	EXPECT_EQ(win::windowThreadId(), GetCurrentThreadId());
	EXPECT_EQ(win::firstThreadId(), GetCurrentThreadId());
}

TEST_F(ToolWindowTest, PostedWorkRunsLaterAndInOrder)
{
	const auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	std::vector<int> order;
	std::thread([&] {
		for (int i = 0; i < 20; ++i) {
			EXPECT_TRUE(postToWindowThread([&order, i] { order.push_back(isWindowThread() ? i : -1); }));
		}
	}).join();
	EXPECT_TRUE(order.empty());
	WinTestHost::runMessages();
	std::vector<int> expected;
	for (int i = 0; i < 20; ++i) {
		expected.push_back(i);
	}
	EXPECT_EQ(order, expected);
}

TEST_F(ToolWindowTest, AnotherThreadMayPostBeforeAnyWindowIsMade)
{
	std::vector<int> order;
	std::promise<void> posted;
	std::promise<void> handled;
	std::thread poster([&] {
		for (int i = 0; i < 3; ++i) {
			EXPECT_TRUE(postToWindowThread([&order, i] { order.push_back(isWindowThread() ? i : -1); }));
		}
		posted.set_value();
		handled.get_future().wait();
	});
	posted.get_future().wait();
	EXPECT_TRUE(order.empty());
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return order.size() == 3; }));
	// One look can miss the window while another process closes one of the same class name.
	EXPECT_TRUE(pumpWindowThreadUntil([] { return hasServiceWindow(); }));
	handled.set_value();
	poster.join();
	EXPECT_EQ(order, (std::vector<int>{0, 1, 2}));
}

// The system removes a hook when the thread that installed it ends.
TEST_F(ToolWindowTest, WorkOfAThreadThatEndedRuns)
{
	std::vector<int> order;
	for (int i = 0; i < 2; ++i) {
		std::thread([&order, i] { EXPECT_TRUE(postToWindowThread([&order, i] { order.push_back(isWindowThread() ? i : -1); })); }).join();
	}
	EXPECT_TRUE(order.empty());
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return order.size() == 2; }, std::chrono::seconds(2)));
	EXPECT_EQ(order, (std::vector<int>{0, 1}));
}

// A new thread starts only when no other thread loads a library.
TEST_F(ToolWindowTest, APostDoesNotWaitWhileALibraryLoads)
{
	using Lock = LONG(NTAPI*)(ULONG, ULONG*, ULONG_PTR*);
	using Unlock = LONG(NTAPI*)(ULONG, ULONG_PTR);
	const HMODULE system = GetModuleHandleW(L"ntdll.dll");
	const auto lock = reinterpret_cast<Lock>(reinterpret_cast<void*>(GetProcAddress(system, "LdrLockLoaderLock")));
	const auto unlock = reinterpret_cast<Unlock>(reinterpret_cast<void*>(GetProcAddress(system, "LdrUnlockLoaderLock")));
	ASSERT_TRUE(lock != nullptr && unlock != nullptr);
	int ran = 0;
	std::promise<void> started;
	std::promise<void> locked;
	std::promise<bool> posted;
	std::future<bool> answer = posted.get_future();
	std::thread poster([&] {
		started.set_value();
		locked.get_future().wait();
		posted.set_value(postToWindowThread([&] { ++ran; }));
	});
	started.get_future().wait();
	ULONG_PTR cookie = 0;
	const LONG status = lock(0, nullptr, &cookie);
	locked.set_value();
	const bool answered = answer.wait_for(std::chrono::seconds(1)) == std::future_status::ready;
	if (status >= 0) {
		unlock(0, cookie);
	}
	poster.join();
	ASSERT_GE(status, 0);
	EXPECT_TRUE(answered);
	EXPECT_TRUE(answer.get());
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return ran == 1; }));
}

TEST_F(ToolWindowTest, SeveralThreadsMayPostTheFirstWorkAtOnce)
{
	constexpr int kThreads = 8;
	constexpr int kPosts = 25;
	std::atomic<int> accepted{0};
	std::atomic<int> done{0};
	int ran = 0;
	std::vector<std::thread> threads;
	for (int t = 0; t < kThreads; ++t) {
		threads.emplace_back([&] {
			for (int i = 0; i < kPosts; ++i) {
				accepted += postToWindowThread([&] { ++ran; }) ? 1 : 0;
			}
			++done;
		});
	}
	while (done < kThreads) {
		WinTestHost::runMessages();
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	pumpWindowThreadUntil([&] { return ran == accepted; });
	EXPECT_EQ(accepted, kThreads * kPosts);
	EXPECT_EQ(ran, kThreads * kPosts);
}

TEST_F(ToolWindowTest, AnotherThreadsPostNeedsTheHostsMainWindow)
{
	ShowWindow(host.window(), SW_HIDE);
	if (win::hostThreadId() != 0) {
		GTEST_SKIP() << "an earlier test of this process found the host's window";
	}
	std::thread([] { EXPECT_FALSE(postToWindowThread([] {})); }).join();
}

TEST_F(ToolWindowTest, AThrowingPostLeavesTheNextOneAlone)
{
	int ran = 0;
	ASSERT_TRUE(postToWindowThread([] { throw 1; }));
	ASSERT_TRUE(postToWindowThread([&] { ++ran; }));
	WinTestHost::runMessages();
	EXPECT_EQ(ran, 1);
}

TEST_F(ToolWindowTest, TheReleaseRunsThePostedWorkAndEndsPosting)
{
	{
		const NativeView view = makeContentView(std::make_shared<PlainContent>(), {10, 10});
		ASSERT_NE(view, nullptr);
	}
	int ran = 0;
	ASSERT_TRUE(postToWindowThread([&] { ++ran; }));
	bool postedWhileReleasing = true;
	ASSERT_TRUE(postToWindowThread([&] { postedWhileReleasing = postToWindowThread([] {}); }));
	releaseWindowPlatform();
	EXPECT_EQ(ran, 1);
	EXPECT_FALSE(postedWhileReleasing);
	EXPECT_FALSE(postToWindowThread([] {}));
	WNDCLASSEXW found{};
	found.cbSize = sizeof found;
	wchar_t name[64];
	swprintf_s(name, L"OfxGrip_%p_Service", static_cast<void*>(win::thisModule()));
	EXPECT_FALSE(GetClassInfoExW(win::thisModule(), name, &found));

	const NativeView again = makeContentView(std::make_shared<PlainContent>(), {10, 10});
	EXPECT_NE(again, nullptr);
	EXPECT_TRUE(GetClassInfoExW(win::thisModule(), name, &found));
	EXPECT_TRUE(postToWindowThread([&] { ++ran; }));
	WinTestHost::runMessages();
	EXPECT_EQ(ran, 2);
}

TEST_F(ToolWindowTest, ALoadAfterTheReleaseTakesWorkAgain)
{
	int ran = 0;
	releaseWindowPlatform();
	EXPECT_FALSE(postToWindowThread([&] { ++ran; }));
	resumeWindowPlatform();
	EXPECT_TRUE(postToWindowThread([&] { ++ran; }));
	WinTestHost::runMessages();
	EXPECT_EQ(ran, 1);
}

TEST_F(ToolWindowTest, AReleaseOnAnotherThreadDropsThePostedWork)
{
	const NativeView view = makeContentView(std::make_shared<PlainContent>(), {10, 10});
	int ran = 0;
	ASSERT_TRUE(postToWindowThread([&] { ++ran; }));
	std::thread([] { releaseWindowPlatform(); }).join();
	EXPECT_FALSE(postToWindowThread([] {}));
	WinTestHost::runMessages();
	EXPECT_EQ(ran, 0);
	EXPECT_TRUE(IsWindow(static_cast<HWND>(view.get())));
}

TEST_F(ToolWindowTest, AReleaseEndsARequestForTheServiceWindow)
{
	int ran = 0;
	std::thread([&] { ASSERT_TRUE(postToWindowThread([&] { ++ran; })); }).join();
	releaseWindowPlatform();
	EXPECT_EQ(ran, 1) << "the release runs the waiting work";
	std::thread([] { EXPECT_FALSE(postToWindowThread([] {})); }).join();
	WinTestHost::runMessages();
	EXPECT_EQ(ran, 1);
	EXPECT_FALSE(hasServiceWindow());
}

TEST_F(ToolWindowTest, AReleaseOnAnotherThreadEndsARequestForTheServiceWindow)
{
	int ran = 0;
	std::thread([&] {
		ASSERT_TRUE(postToWindowThread([&] { ++ran; }));
		releaseWindowPlatform();
		EXPECT_FALSE(postToWindowThread([] {}));
	}).join();
	WinTestHost::runMessages();
	EXPECT_EQ(ran, 0);
	EXPECT_FALSE(hasServiceWindow());
}

TEST_F(ToolWindowTest, AViewHeldAcrossTheReleaseIsSafe)
{
	const auto content = std::make_shared<PlainContent>();
	NativeView view = makeContentView(content, {10, 10});
	releaseWindowPlatform();
	content->invalidate();
	view.reset();
}
