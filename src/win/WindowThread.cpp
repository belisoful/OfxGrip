// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "WindowThread.hpp"

#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <deque>
#include <iterator>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr UINT kRunNext = WM_APP + 1;

struct Service {
	/*! Guards every member, so a post and the release never overlap. */
	std::mutex mutex;
	std::deque<std::function<void()>> work;
	/*! A message-only window. */
	HWND window{nullptr};
	/*! Makes the window on the host's thread, for work another thread posted before there was one. */
	HHOOK request{nullptr};
	/*! The thread that made the request. The system removes a hook when its thread ends. */
	HANDLE requester{nullptr};
	/*! Set by the release, cleared when the window is made again. */
	bool released{false};
	std::map<std::wstring, ATOM> classes;
	std::vector<void (*)()> releases;
};

Service& service()
{
	// Never destroyed: a render thread may post while the process ends.
	static auto* shared = new Service();
	return *shared;
}

DWORD findFirstThread() noexcept
{
	const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	if (snapshot == INVALID_HANDLE_VALUE) {
		return 0;
	}
	const DWORD process = GetCurrentProcessId();
	DWORD first = 0;
	ULONGLONG earliest = 0;
	THREADENTRY32 entry{};
	entry.dwSize = sizeof entry;
	for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
		if (entry.th32OwnerProcessID != process) {
			continue;
		}
		const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
		if (thread == nullptr) {
			continue;
		}
		FILETIME created{};
		FILETIME exited{};
		FILETIME kernel{};
		FILETIME user{};
		if (GetThreadTimes(thread, &created, &exited, &kernel, &user)) {
			const ULONGLONG at = (static_cast<ULONGLONG>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
			if (first == 0 || at < earliest) {
				first = entry.th32ThreadID;
				earliest = at;
			}
		}
		CloseHandle(thread);
	}
	CloseHandle(snapshot);
	return first;
}

struct MainWindowSearch {
	HWND found{nullptr};
	LONGLONG area{0};
};

BOOL CALLBACK considerWindow(HWND window, LPARAM parameter)
{
	auto& search = *reinterpret_cast<MainWindowSearch*>(parameter);
	DWORD process = 0;
	GetWindowThreadProcessId(window, &process);
	if (process != GetCurrentProcessId() || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) != nullptr || window == GetConsoleWindow()) {
		return TRUE;
	}
	if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0) {
		return TRUE;
	}
	// The restored size, so a minimized window counts as large as it is.
	WINDOWPLACEMENT placement{};
	placement.length = sizeof placement;
	if (!GetWindowPlacement(window, &placement)) {
		return TRUE;
	}
	const RECT& r = placement.rcNormalPosition;
	const LONGLONG area = static_cast<LONGLONG>(r.right - r.left) * (r.bottom - r.top);
	if (area > search.area) {
		search = {window, area};
	}
	return TRUE;
}

void run(const std::function<void()>& work) noexcept
{
	try {
		work();
	} catch (...) {
		// Nothing above this frame but the host's message loop.
	}
}

LRESULT CALLBACK serviceProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == kRunNext) {
		std::function<void()> next;
		{
			const std::lock_guard<std::mutex> lock(service().mutex);
			if (service().work.empty()) {
				return 0;
			}
			next = std::move(service().work.front());
			service().work.pop_front();
		}
		run(next);
		return 0;
	}
	if (message == WM_NCDESTROY) {
		const std::lock_guard<std::mutex> lock(service().mutex);
		if (service().window == window) {
			service().window = nullptr;
		}
	}
	return DefWindowProcW(window, message, wParam, lParam);
}

/*! Whether the hook is still in place. The lock is held. */
bool requestLives(const Service& shared) noexcept
{
	return shared.request != nullptr && WaitForSingleObject(shared.requester, 0) == WAIT_TIMEOUT;
}

/*! Ends the request for the window. The lock is held. False when none was open. */
bool endRequest(Service& shared) noexcept
{
	if (shared.request == nullptr) {
		return false;
	}
	if (requestLives(shared)) {
		UnhookWindowsHookEx(shared.request);
	}
	CloseHandle(shared.requester);
	shared.request = nullptr;
	shared.requester = nullptr;
	return true;
}

/*! Null with the window already made, and when the system refuses it. `requested` tells a call for
    another thread's work, which makes no window after the release. */
HWND makeServiceWindow(bool requested) noexcept
{
	Service& shared = service();
	const LPCWSTR name = win::windowClass(L"Service", &serviceProcedure, 0);
	const HWND window = name == nullptr ? nullptr : CreateWindowExW(0, name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, win::thisModule(), nullptr);
	std::deque<std::function<void()>> dropped;
	{
		const std::lock_guard<std::mutex> lock(shared.mutex);
		endRequest(shared);
		if (!requested || !shared.released) {
			shared.window = window;
			shared.released = window == nullptr;
			if (window == nullptr) {
				dropped.swap(shared.work);
			}
			for (std::size_t i = 0; i < shared.work.size(); ++i) {
				PostMessageW(window, kRunNext, 0, 0);
			}
			return window;
		}
	}
	if (window != nullptr) {
		DestroyWindow(window);
	}
	return nullptr;
}

/*! Runs on the host's thread when it takes its next message. */
LRESULT CALLBACK requestProcedure(int code, WPARAM wParam, LPARAM lParam)
{
	if (code == HC_ACTION) {
		bool open = false;
		{
			const std::lock_guard<std::mutex> lock(service().mutex);
			open = service().request != nullptr;
		}
		if (open) {
			makeServiceWindow(true);
		}
	}
	return CallNextHookEx(nullptr, code, wParam, lParam);
}

/*! Asks the host's thread to make the window. The lock is held. */
bool requestServiceWindow(Service& shared) noexcept
{
	const DWORD thread = win::hostThreadId();
	if (thread == 0) {
		return false;
	}
	if (!requestLives(shared)) {
		endRequest(shared);
		HANDLE self = nullptr;
		if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self, SYNCHRONIZE, FALSE, 0)) {
			return false;
		}
		shared.request = SetWindowsHookExW(WH_GETMESSAGE, &requestProcedure, nullptr, thread);
		if (shared.request == nullptr) {
			CloseHandle(self);
			return false;
		}
		shared.requester = self;
	}
	if (PostThreadMessageW(thread, WM_NULL, 0, 0)) {
		return true;
	}
	endRequest(shared);
	return false;
}

/*! Keeps the binary in memory until the process ends. */
void pinModule() noexcept
{
	HMODULE module = nullptr;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&serviceProcedure), &module);
}

/*! Unregisters every class. False when a window of one is still open. */
bool unregisterClasses() noexcept
{
	const std::lock_guard<std::mutex> lock(service().mutex);
	std::erase_if(service().classes, [](const auto& entry) { return UnregisterClassW(MAKEINTRESOURCEW(entry.second), win::thisModule()) != FALSE; });
	return service().classes.empty();
}

}  // namespace

namespace win {

HINSTANCE thisModule() noexcept
{
	HMODULE module = nullptr;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&serviceProcedure), &module);
	return module;
}

HWND hostMainWindow() noexcept
{
	MainWindowSearch search;
	EnumWindows(&considerWindow, reinterpret_cast<LPARAM>(&search));
	return search.found;
}

DWORD firstThreadId() noexcept
{
	static std::atomic<DWORD> known{0};
	DWORD id = known.load();
	if (id == 0) {
		id = findFirstThread();
		known.store(id);
	}
	return id;
}

DWORD hostThreadId() noexcept
{
	static std::atomic<DWORD> known{0};
	if (const DWORD id = known.load(); id != 0) {
		return id;
	}
	const HWND window = hostMainWindow();
	if (window == nullptr) {
		return 0;
	}
	const DWORD id = GetWindowThreadProcessId(window, nullptr);
	known.store(id);
	return id;
}

DWORD windowThreadId() noexcept
{
	const DWORD id = hostThreadId();
	return id != 0 ? id : firstThreadId();
}

HWND serviceWindow() noexcept
{
	if (!isToolWindowThread()) {
		return nullptr;
	}
	{
		const std::lock_guard<std::mutex> lock(service().mutex);
		if (service().window != nullptr) {
			service().released = false;
			return service().window;
		}
	}
	return makeServiceWindow(false);
}

LPCWSTR windowClass(const wchar_t* name, WNDPROC procedure, UINT style) noexcept
{
	const HINSTANCE module = thisModule();
	wchar_t full[96];
	std::swprintf(full, std::size(full), L"OfxGrip_%p_%ls", static_cast<void*>(module), name);
	const std::lock_guard<std::mutex> lock(service().mutex);
	try {
		if (const auto known = service().classes.find(full); known != service().classes.end()) {
			return MAKEINTRESOURCEW(known->second);
		}
		WNDCLASSEXW description{};
		description.cbSize = sizeof description;
		description.style = style;
		description.lpfnWndProc = procedure;
		description.hInstance = module;
		// IDC_ARROW, which is a narrow string without UNICODE.
		description.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
		description.lpszClassName = full;
		const ATOM atom = RegisterClassExW(&description);
		if (atom == 0) {
			return nullptr;
		}
		service().classes.emplace(full, atom);
		return MAKEINTRESOURCEW(atom);
	} catch (...) {
		return nullptr;
	}
}

void onWindowRelease(void (*release)()) noexcept
{
	const std::lock_guard<std::mutex> lock(service().mutex);
	std::vector<void (*)()>& releases = service().releases;
	if (std::find(releases.begin(), releases.end(), release) == releases.end()) {
		releases.push_back(release);
	}
}

double pixelsPerPoint(HWND window) noexcept
{
	const UINT dpi = GetDpiForWindow(window);
	return dpi != 0 ? static_cast<double>(dpi) / USER_DEFAULT_SCREEN_DPI : 1.0;
}

std::wstring wide(const std::string& utf8)
{
	const int length = static_cast<int>(utf8.size());
	const int count = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), length, nullptr, 0);
	std::wstring out(static_cast<std::size_t>(std::max(0, count)), L'\0');
	if (count > 0) {
		MultiByteToWideChar(CP_UTF8, 0, utf8.data(), length, out.data(), count);
	}
	return out;
}

}  // namespace win

bool isToolWindowThread() noexcept
{
	return GetCurrentThreadId() == win::windowThreadId();
}

bool postToToolWindowThread(std::function<void()> work)
{
	Service& shared = service();
	bool start = false;
	{
		const std::lock_guard<std::mutex> lock(shared.mutex);
		start = shared.window == nullptr && !shared.released;
	}
	if (start) {
		win::serviceWindow();
	}
	const std::lock_guard<std::mutex> lock(shared.mutex);
	if (shared.released) {
		return false;
	}
	shared.work.push_back(std::move(work));
	if (shared.window != nullptr ? !PostMessageW(shared.window, kRunNext, 0, 0) : !requestServiceWindow(shared)) {
		shared.work.pop_back();
		return false;
	}
	return true;
}

void releaseToolWindows() noexcept
{
	Service& shared = service();
	const bool onThread = isToolWindowThread();
	std::deque<std::function<void()>> left;
	std::vector<void (*)()> releases;
	HWND window = nullptr;
	bool requested = false;
	{
		const std::lock_guard<std::mutex> lock(shared.mutex);
		shared.released = true;
		requested = endRequest(shared);
		left.swap(shared.work);
		window = shared.window;
		if (onThread) {
			releases.swap(shared.releases);
		}
	}
	if (onThread) {
		for (const std::function<void()>& work : left) {
			run(work);
		}
		if (window != nullptr) {
			DestroyWindow(window);
		}
		for (void (*release)() : releases) {
			release();
		}
	}
	// Off the window thread the windows stay, and so does the code they call. The request's procedure
	// may still run there.
	if (!unregisterClasses() || (requested && !onThread)) {
		pinModule();
	}
}

OFXGRIP_NAMESPACE_END
