// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/PluginRegistry.hpp>

#include <array>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace detail {

template <std::size_t... I>
constexpr std::array<SetHostFn, sizeof...(I)> makeSetHostTable(std::index_sequence<I...>)
{
	return {{&slotSetHost<static_cast<int>(I)>...}};
}

template <std::size_t... I>
constexpr std::array<MainEntryFn, sizeof...(I)> makeMainEntryTable(std::index_sequence<I...>)
{
	return {{&slotMainEntry<static_cast<int>(I)>...}};
}

SetHostFn setHostTrampoline(int index) noexcept
{
	static constexpr auto table = makeSetHostTable(std::make_index_sequence<kMaxPluginsPerBundle>{});
	if (index < 0 || index >= kMaxPluginsPerBundle) {
		return nullptr;
	}
	return table[static_cast<std::size_t>(index)];
}

MainEntryFn mainEntryTrampoline(int index) noexcept
{
	static constexpr auto table = makeMainEntryTable(std::make_index_sequence<kMaxPluginsPerBundle>{});
	if (index < 0 || index >= kMaxPluginsPerBundle) {
		return nullptr;
	}
	return table[static_cast<std::size_t>(index)];
}

template <std::size_t... I>
constexpr std::array<OfxCustomParamInterpFuncV1*, sizeof...(I)> makeCustomInterpolationTable(std::index_sequence<I...>)
{
	return {{&slotCustomInterpolation<static_cast<int>(I)>...}};
}

OfxCustomParamInterpFuncV1* customInterpolationTrampoline(int index) noexcept
{
	static constexpr auto table = makeCustomInterpolationTable(std::make_index_sequence<kMaxPluginsPerBundle>{});
	if (index < 0 || index >= kMaxPluginsPerBundle) {
		return nullptr;
	}
	return table[static_cast<std::size_t>(index)];
}

}  // namespace detail

// ---- PluginRegistry -----------------------------------------------------------------------------

PluginRegistry& PluginRegistry::instance()
{
	static PluginRegistry registry;
	return registry;
}

PluginRegistry::PluginRegistry() = default;
PluginRegistry::~PluginRegistry() = default;

int PluginRegistry::add(const std::string& identifier, std::size_t slotCount, const SlotMaker& make)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (slots_.size() + slotCount > static_cast<std::size_t>(kMaxPluginsPerBundle)) {
		return -1;
	}
	for (const auto& slot : slots_) {
		if (slot->identifier() == identifier) {
			return -1;
		}
	}
	const int first = static_cast<int>(slots_.size());
	for (std::size_t i = 0; i < slotCount; ++i) {
		slots_.push_back(make(static_cast<int>(slots_.size()), i));
	}
	return first;
}

int PluginRegistry::count() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return static_cast<int>(slots_.size());
}

OfxPlugin* PluginRegistry::plugin(int index)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (index < 0 || index >= static_cast<int>(slots_.size())) {
		return nullptr;
	}
	return slots_[static_cast<std::size_t>(index)]->plugin();
}

void PluginRegistry::setGlobalHost(const OfxHost* host)
{
	std::lock_guard<std::mutex> lock(mutex_);
	globalHost_ = host;
}

void PluginRegistry::ensureRegistered(void (*registerFunction)())
{
	bool run = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!registered_) {
			registered_ = true;
			run = true;
		}
	}
	if (run && registerFunction != nullptr) {
		registerFunction();
	}
}

void PluginRegistry::clear()
{
	std::lock_guard<std::mutex> lock(mutex_);
	slots_.clear();
	registered_ = false;
	globalHost_ = nullptr;
}

void PluginRegistry::setHost(int index, OfxHost* host)
{
	EntrySlot* slot = nullptr;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (index >= 0 && index < static_cast<int>(slots_.size())) {
			slot = slots_[static_cast<std::size_t>(index)].get();
		}
	}
	if (slot != nullptr) {
		slot->setHost(host);
	}
}

OfxStatus PluginRegistry::interactEntry(int index, const char* action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
{
	EntrySlot* slot = nullptr;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (index >= 0 && index < static_cast<int>(slots_.size())) {
			slot = slots_[static_cast<std::size_t>(index)].get();
		}
	}
	if (slot == nullptr) {
		return kOfxStatErrBadHandle;
	}
	return slot->interactEntry(action, handle, inArgs, outArgs);
}

OfxStatus PluginRegistry::customInterpolation(int index, OfxParamSetHandle paramSet, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
{
	EntrySlot* slot = nullptr;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (index >= 0 && index < static_cast<int>(slots_.size())) {
			slot = slots_[static_cast<std::size_t>(index)].get();
		}
	}
	if (slot == nullptr) {
		return kOfxStatErrBadHandle;
	}
	return slot->customInterpolation(paramSet, inArgs, outArgs);
}

OfxStatus PluginRegistry::mainEntry(int index, const char* action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
{
	EntrySlot* slot = nullptr;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (index >= 0 && index < static_cast<int>(slots_.size())) {
			slot = slots_[static_cast<std::size_t>(index)].get();
		}
	}
	if (slot == nullptr) {
		return kOfxStatErrBadHandle;
	}
	return slot->mainEntry(action, handle, inArgs, outArgs);
}

// ---- trampolines --------------------------------------------------------------------------------

namespace detail {

template <int N>
OfxStatus slotInteractEntry(const char* action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
{
	return PluginRegistry::instance().interactEntry(N, action, handle, inArgs, outArgs);
}

template <std::size_t... I>
constexpr std::array<InteractEntryFn, sizeof...(I)> makeInteractTable(std::index_sequence<I...>)
{
	return {{&slotInteractEntry<static_cast<int>(I)>...}};
}

InteractEntryFn interactEntryTrampoline(int index) noexcept
{
	static constexpr auto table = makeInteractTable(std::make_index_sequence<kMaxPluginsPerBundle>{});
	if (index < 0 || index >= kMaxPluginsPerBundle) {
		return nullptr;
	}
	return table[static_cast<std::size_t>(index)];
}

}  // namespace detail

OFXGRIP_NAMESPACE_END
