// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Telemetry.hpp
	@brief Usage telemetry: capture rules over the event bus, an idle latch, and a sink seam.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripGoogleAnalytics` without its transport.
	The extension observes every event the instance's bus posts and logs an event a capture rule
	accepts. Rules run in ascending priority, and the first rule that matches decides. An event no
	rule matches is denied, so a missing catch-all rule never logs everything. The idle latch logs
	the first event of a burst, such as a slider drag, and holds the rest until the key has been
	idle for `latchInterval`.

	A `TelemetrySink` sends what the extension logs. The framework ships no sink: with none
	registered, the extension evaluates rules and logs nothing, as FxGrip does without Firebase.
	The manifest property `googleanalytics` names the measurement identifier and loads the
	extension. An empty value, or one that starts with `-`, leaves it out.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The manifest property that names the measurement identifier. Introduced in OfxGrip 0.5.0. */
inline constexpr std::string_view kTelemetryProperty = "googleanalytics";

/*! The transport. `log` runs on the thread that posted the event. Introduced in OfxGrip 0.5.0. */
class TelemetrySink {
public:
	virtual ~TelemetrySink() = default;
	/*! Sends one event under a measurement identifier. The parameters hold `Plugin UUID`,
	    `Plugin Name`, and, for an event about a parameter, `Parameter ID`. */
	virtual void log(std::string_view measurementId, std::string_view event, const std::map<std::string, Value>& parameters) = 0;
};

/*! The process-wide sink every telemetry extension sends to. Introduced in OfxGrip 0.5.0. */
class TelemetrySinks {
public:
	/*! Registers the sink, or removes it with null. */
	static void set(std::shared_ptr<TelemetrySink> sink);
	static std::shared_ptr<TelemetrySink> current();
};

/*! What a capture rule sees: the event's name (`toString(EventId)`), the parameter it is about
    (`kParameterIdNone` for none), and the event itself. Introduced in OfxGrip 0.5.0. */
struct TelemetryEvent {
	std::string_view name;
	ParameterId parameter{kParameterIdNone};
	const Event& event;
};

/*! The extension. Introduced in OfxGrip 0.5.0. */
class TelemetryExtension final : public Extension {
public:
	using Predicate = std::function<bool(const TelemetryEvent& event)>;
	/*! The clock the latch reads, in seconds. */
	using Clock = std::function<double()>;
	/*! A rule's handle, for `removeCaptureRule`. */
	using RuleId = std::uint64_t;

	/*! One rule. Lower priorities run first; equal priorities run in the order added. */
	struct CaptureRule {
		RuleId id{0};
		std::string pattern;  /*!< The name pattern, or empty for a predicate rule. */
		Predicate matches;
		bool accept{true};
		int priority{0};
	};

	/*! An extension that sends to `sink`, or to `TelemetrySinks::current()` when it is null. */
	explicit TelemetryExtension(std::string measurementId, std::shared_ptr<TelemetrySink> sink = nullptr, Clock clock = {});

	std::string name() const override { return "Telemetry"; }
	std::vector<EventId> interests() const override;
	int priority(EventId id) const override;
	void handle(Event& event) override;
	/*! Adds FxGrip's default rules: accept `FinishSetup`, `AddedToDocument`, and
	    `DestroyInstance`; deny the `Api…` traffic at 32001 and everything else at 32700. */
	bool load(EffectHost& host, int index) override;

	const std::string& measurementId() const noexcept { return measurementId_; }

	/*! Adds a rule that matches the event name against a pattern, where `*` matches any run of
	    characters and `?` one character. A leading `-` denies and a leading `+` accepts; the sign
	    is not part of the pattern. */
	RuleId addCaptureEvent(std::string_view signedPattern, int priority = 0);
	RuleId addCaptureEvent(std::string pattern, bool accept, int priority);
	/*! Adds a rule over the event and its parameter. */
	RuleId addCaptureRule(Predicate matches, bool accept, int priority = 0);
	/*! Removes a rule. Returns false when no rule has the handle. */
	bool removeCaptureRule(RuleId id);
	/*! The rules in evaluation order. */
	std::vector<CaptureRule> captureRules() const;

	/*! The idle window, in seconds. Zero or less logs every accepted event. The default is 0.5. */
	double latchInterval() const;
	void setLatchInterval(double seconds);

	/*! Runs an event through the rules and the latch, and sends it when both pass. Returns true
	    when the event was sent. `handle` calls it for every event the bus posts. */
	bool capture(const TelemetryEvent& event);

	/*! Whether a name matches a pattern of `*` and `?` wildcards. */
	static bool matchesPattern(std::string_view pattern, std::string_view name) noexcept;

private:
	bool latchOpens(const std::string& key);

	std::string measurementId_;
	std::shared_ptr<TelemetrySink> sink_;
	Clock clock_;
	std::string uuid_;
	std::string pluginName_;
	mutable std::mutex mutex_;
	std::vector<CaptureRule> rules_;
	RuleId nextRule_{1};
	double latchInterval_{0.5};
	std::map<std::string, double> lastSeen_;
};

OFXGRIP_FXGRIP_NAMESPACE_END
