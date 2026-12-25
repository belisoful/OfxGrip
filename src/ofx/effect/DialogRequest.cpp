// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/DialogRequest.hpp>

#include <ofxgrip/ofx/api/SuiteApi.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <map>
#include <memory>
#include <mutex>

OFXGRIP_NAMESPACE_BEGIN

namespace {

struct Request {
	const ImageEffect* effect{nullptr};
	std::function<void()> dialog;
};

/*! The address of a request's key is what the host gets, so a pointer from elsewhere never names
    one. */
struct Requests {
	std::mutex mutex;
	std::map<const void*, std::pair<std::unique_ptr<char>, Request>> pending;
};

Requests& requests()
{
	static Requests table;
	return table;
}

}  // namespace

Error requestDialog(ImageEffect& effect, std::function<void()> dialog)
{
	const DialogApiV1 api(effect.host().suites());
	if (!api.available()) {
		return Error::make(ErrorCode::Unsupported, "The host has no dialog suite");
	}
	auto key = std::make_unique<char>();
	void* token = key.get();
	{
		std::lock_guard<std::mutex> lock(requests().mutex);
		requests().pending[token] = {std::move(key), Request{&effect, std::move(dialog)}};
	}
	// The host may run the action inside this call, so the table is free across it.
	Error e = api.request(token);
	if (e) {
		std::lock_guard<std::mutex> lock(requests().mutex);
		requests().pending.erase(token);
	}
	return e;
}

namespace detail {

bool runDialog(const void* token)
{
	Request request;
	{
		std::lock_guard<std::mutex> lock(requests().mutex);
		const auto it = requests().pending.find(token);
		if (it == requests().pending.end()) {
			return false;
		}
		request = std::move(it->second.second);
		requests().pending.erase(it);
	}
	if (request.dialog) {
		request.dialog();
	}
	return true;
}

void dropDialogs(const ImageEffect& effect) noexcept
{
	std::lock_guard<std::mutex> lock(requests().mutex);
	std::erase_if(requests().pending, [&](const auto& entry) { return entry.second.second.effect == &effect; });
}

}  // namespace detail

OFXGRIP_NAMESPACE_END
