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

DWORD windowThreadId() noexcept
{
	static std::atomic<DWORD> known{0};
	if (const DWORD id = known.load(); id != 0) {
		return id;
	}
	const HWND window = hostMainWindow();
	if (window == nullptr) {
		return firstThreadId();
	}
	const DWORD id = GetWindowThreadProcessId(window, nullptr);
	known.store(id);
	return id;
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
	const LPCWSTR name = windowClass(L"Service", &serviceProcedure, 0);
	if (name == nullptr) {
		return nullptr;
	}
	const HWND window = CreateWindowExW(0, name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, thisModule(), nullptr);
	const std::lock_guard<std::mutex> lock(service().mutex);
	service().window = window;
	service().released = window == nullptr;
	return window;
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
	if (shared.released || shared.window == nullptr) {
		return false;
	}
	shared.work.push_back(std::move(work));
	if (!PostMessageW(shared.window, kRunNext, 0, 0)) {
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
	{
		const std::lock_guard<std::mutex> lock(shared.mutex);
		shared.released = true;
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
	// Off the window thread the windows stay, and so does the code they call.
	if (!unregisterClasses()) {
		pinModule();
	}
}

OFXGRIP_NAMESPACE_END
