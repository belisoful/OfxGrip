// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostServices.hpp
	@brief The host seam: the abstract services an effect, its parameters, and its extensions
	       reach the host through.

	Introduced in OfxGrip 0.1.0. This is FxGrip's `FxGripEffectHost` plus `FxGripAPIAccessing`
	retyped as the neutral interface `Research/Comparison.md` §5.5 proposes. The OFX adapter
	implements every service over the suites; the mini host and the tests implement them over
	fakes. Each service names the phases in which it is valid, and the adapter checks the phase in
	debug builds.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/adapters/fxgrip/Flags.hpp>
#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The plug-in's and the instance's identity. The plug-in identity comes from the manifest,
    which ends FxGrip's dependency on a private host member. */
struct Identity {
	std::string pluginId;         /*!< The OFX identifier. */
	std::string pluginUuid;       /*!< The manifest UUID. */
	Version pluginVersion;
	std::string instanceId;       /*!< Unique per instance in this process. */
	std::filesystem::path bundlePath;
};

/*! Typed parameter access at a time. Every call posts the matching API event, so observers can
    localize labels, mirror values, or veto writes. */
class ParameterService {
public:
	virtual ~ParameterService() = default;

	/*! The value at a time. */
	virtual Error get(ParameterId id, Time time, Value& out) = 0;
	/*! The value at the current time, where the host defines one. */
	virtual Error getCurrent(ParameterId id, Value& out) = 0;
	/*! Writes a keyframe at a time, or the value when the parameter does not animate. */
	virtual Error set(ParameterId id, Time time, const Value& value) = 0;
	/*! Writes the value at the current time. */
	virtual Error setCurrent(ParameterId id, const Value& value) = 0;
	virtual Error getFlags(ParameterId id, HostFlags& out) = 0;
	virtual Error setFlags(ParameterId id, HostFlags flags) = 0;
	virtual Error getLabel(ParameterId id, std::string& out) = 0;
	virtual Error setLabel(ParameterId id, std::string_view label) = 0;
	virtual Error setHint(ParameterId id, std::string_view hint) = 0;
	virtual Error setOptions(ParameterId id, const std::vector<ChoiceOption>& options) = 0;
	virtual Error setRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) = 0;
	virtual Error setDisplayRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) = 0;
	virtual Error keyframeCount(ParameterId id, int& out) = 0;
	virtual Error keyframeTime(ParameterId id, int index, Time& out) = 0;
	virtual Error deleteAllKeyframes(ParameterId id) = 0;
	/*! Whether a write is legal right now. */
	virtual bool canWrite() const = 0;
	/*! The manifest record for an ID, or null. */
	virtual const ParameterSpec* spec(ParameterId id) const = 0;
	/*! The value a record's default stands for. A host that knows the project places a fractional
	    default in it. Introduced in OfxGrip 0.5.0. */
	virtual Value defaultValue(const ParameterSpec& spec) const { return spec.defaultValue; }
	/*! The ID for a key, or `kParameterIdNone`. */
	virtual ParameterId idForKey(std::string_view key) const = 0;
	/*! Every parameter the host holds for this instance, in declaration order. */
	virtual std::vector<ParameterId> ids() const = 0;
};

/*! The complete seam. */
class HostServices {
public:
	virtual ~HostServices() = default;
	virtual const Identity& identity() const = 0;
	virtual const HostProfile& profile() const = 0;
	virtual Phase phase() const = 0;
	virtual ParameterService& parameters() = 0;
	virtual PersistenceService& persistence() = 0;
	virtual FeedbackService& feedback() = 0;
	virtual ThreadingService& threading() = 0;
	virtual LogService& log() = 0;
	virtual TimeService& time() = 0;
	virtual PathService& paths() = 0;
};

/*! An RAII window for parameter writes outside a host callback: OfxGrip's form of FxGrip's
    out-of-band access. On OFX it brackets `paramEditBegin`/`paramEditEnd`, so the writes form one
    undo step. The destructor closes the window and posts `Flush` when `flush` was requested. */
class EditScope {
public:
	EditScope(HostServices& services, std::string_view name, bool flushOnClose = true);
	~EditScope();
	EditScope(const EditScope&) = delete;
	EditScope& operator=(const EditScope&) = delete;
	bool open() const noexcept { return open_; }
	void close();

	/*! The hook the adapter installs. */
	struct Hooks {
		std::function<Error(std::string_view)> begin;
		std::function<Error()> end;
		std::function<void()> flush;
	};
	static void setHooks(HostServices& services, Hooks hooks);

private:
	HostServices& services_;
	bool flush_;
	bool open_{false};
};

OFXGRIP_FXGRIP_NAMESPACE_END
