// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Command.hpp
	@brief The commands AEGrip's bridge answers, for a source that overrides `Effect::command`.

	Introduced in OfxGrip 0.5.0. OpenFX calls a plug-in with actions, and none is one of these. Nothing here
	calls `Effect::command`.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>

#include <cstdint>
#include <string_view>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! A command of AEGrip. */
enum class Command : std::uint8_t {
	Unknown = 0,               /*!< Anything else. */
	About,
	GlobalSetup,
	GlobalSetdown,
	ParamsSetup,
	SequenceSetup,
	SequenceResetup,
	SequenceFlatten,
	GetFlattenedSequenceData,
	SequenceSetdown,
	Options,
	Render,
	SmartPreRender,
	SmartRender,
	SmartRenderGpu,
	GpuDeviceSetup,
	GpuDeviceSetdown,
	UserChangedParam,
	UpdateParamsUI,
	Event,
	ArbitraryCallback,
	GetExternalDependencies,
	QueryDynamicFlags,
	CompletelyGeneral,
	Count,
};

/*! The name of a command. */
std::string_view toString(Command command) noexcept;

/*! One call of the entry point in AEGrip. */
struct CommandCall {
	Command command{Command::Unknown};
	int selector{0};                 /*!< The number the host sent. */
	const void* arguments{nullptr};  /*!< What came with it. */
};

OFXGRIP_AEGRIP_NAMESPACE_END
