// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/Telemetry.hpp>

#include <algorithm>
#include <chrono>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

std::mutex& sinkMutex()
{
	static std::mutex mutex;
	return mutex;
}

std::shared_ptr<TelemetrySink>& sinkSlot()
{
	static std::shared_ptr<TelemetrySink> sink;
	return sink;
}

double steadySeconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

ParameterId parameterOf(const Event& event)
{
	if (const auto* change = dynamic_cast<const ChangeEvent*>(&event)) {
		return change->parameter;
	}
	if (const auto* api = dynamic_cast<const ApiEvent*>(&event)) {
		return api->parameter;
	}
	return kParameterIdNone;
}

}  // namespace

void TelemetrySinks::set(std::shared_ptr<TelemetrySink> sink)
{
	std::lock_guard<std::mutex> lock(sinkMutex());
	sinkSlot() = std::move(sink);
}

std::shared_ptr<TelemetrySink> TelemetrySinks::current()
{
	std::lock_guard<std::mutex> lock(sinkMutex());
	return sinkSlot();
}

TelemetryExtension::TelemetryExtension(std::string measurementId, std::shared_ptr<TelemetrySink> sink, Clock clock)
: measurementId_(std::move(measurementId)), sink_(std::move(sink)), clock_(clock ? std::move(clock) : Clock(steadySeconds))
{
}

std::vector<EventId> TelemetryExtension::interests() const
{
	std::vector<EventId> all;
	for (std::size_t i = 0; i < static_cast<std::size_t>(EventId::Count); ++i) {
		all.push_back(static_cast<EventId>(i));
	}
	return all;
}

int TelemetryExtension::priority(EventId) const
{
	return kPriorityLast;
}

bool TelemetryExtension::load(EffectHost& host, int index)
{
	if (!Extension::load(host, index)) {
		return false;
	}
	const EffectManifest& manifest = host.manifest();
	uuid_ = manifest.identity.uuid.empty() ? manifest.identity.ofxId : manifest.identity.uuid;
	pluginName_ = manifest.identity.name;
	addCaptureEvent(toString(EventId::FinishSetup));
	addCaptureEvent(toString(EventId::AddedToDocument));
	addCaptureEvent(toString(EventId::DestroyInstance));
	addCaptureEvent("-Api*", 32001);
	addCaptureEvent("-*", 32700);
	return true;
}

void TelemetryExtension::handle(Event& event)
{
	capture(TelemetryEvent{toString(event.id), parameterOf(event), event});
}

TelemetryExtension::RuleId TelemetryExtension::addCaptureEvent(std::string_view signedPattern, int priority)
{
	bool accept = true;
	if (!signedPattern.empty() && (signedPattern.front() == '-' || signedPattern.front() == '+')) {
		accept = signedPattern.front() == '+';
		signedPattern.remove_prefix(1);
	}
	return addCaptureEvent(std::string(signedPattern), accept, priority);
}

TelemetryExtension::RuleId TelemetryExtension::addCaptureEvent(std::string pattern, bool accept, int priority)
{
	CaptureRule rule;
	rule.pattern = pattern;
	rule.matches = [pattern](const TelemetryEvent& event) {
		return matchesPattern(pattern, event.name);
	};
	rule.accept = accept;
	rule.priority = priority;
	std::lock_guard<std::mutex> lock(mutex_);
	rule.id = nextRule_++;
	// Insertion after every rule of the same or lower priority keeps the order stable.
	const auto at = std::upper_bound(rules_.begin(), rules_.end(), priority, [](int p, const CaptureRule& r) { return p < r.priority; });
	rules_.insert(at, std::move(rule));
	return nextRule_ - 1;
}

TelemetryExtension::RuleId TelemetryExtension::addCaptureRule(Predicate matches, bool accept, int priority)
{
	CaptureRule rule;
	rule.matches = std::move(matches);
	rule.accept = accept;
	rule.priority = priority;
	std::lock_guard<std::mutex> lock(mutex_);
	rule.id = nextRule_++;
	const auto at = std::upper_bound(rules_.begin(), rules_.end(), priority, [](int p, const CaptureRule& r) { return p < r.priority; });
	rules_.insert(at, std::move(rule));
	return nextRule_ - 1;
}

bool TelemetryExtension::removeCaptureRule(RuleId id)
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto found = std::find_if(rules_.begin(), rules_.end(), [id](const CaptureRule& r) { return r.id == id; });
	if (found == rules_.end()) {
		return false;
	}
	rules_.erase(found);
	return true;
}

std::vector<TelemetryExtension::CaptureRule> TelemetryExtension::captureRules() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return rules_;
}

double TelemetryExtension::latchInterval() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return latchInterval_;
}

void TelemetryExtension::setLatchInterval(double seconds)
{
	std::lock_guard<std::mutex> lock(mutex_);
	latchInterval_ = seconds;
}

bool TelemetryExtension::capture(const TelemetryEvent& event)
{
	bool accepted = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		for (const CaptureRule& rule : rules_) {
			if (rule.matches && rule.matches(event)) {
				accepted = rule.accept;
				break;
			}
		}
	}
	if (!accepted) {
		return false;
	}
	std::string key(event.name);
	if (event.parameter != kParameterIdNone) {
		// A control byte keeps a name-and-parameter key apart from every plain name.
		key += '\x01';
		key += std::to_string(event.parameter);
	}
	if (!latchOpens(key)) {
		return false;
	}
	const std::shared_ptr<TelemetrySink> sink = sink_ ? sink_ : TelemetrySinks::current();
	if (!sink || measurementId_.empty()) {
		return false;
	}
	std::map<std::string, Value> parameters{{"Plugin UUID", Value(uuid_)}, {"Plugin Name", Value(pluginName_)}};
	if (event.parameter != kParameterIdNone) {
		parameters["Parameter ID"] = Value(static_cast<int>(event.parameter));
	}
	sink->log(measurementId_, event.name, parameters);
	return true;
}

bool TelemetryExtension::latchOpens(const std::string& key)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (latchInterval_ <= 0.0) {
		return true;
	}
	const double now = clock_();
	const auto found = lastSeen_.find(key);
	const bool idle = found == lastSeen_.end() || now - found->second >= latchInterval_;
	lastSeen_[key] = now;
	return idle;
}

bool TelemetryExtension::matchesPattern(std::string_view pattern, std::string_view name) noexcept
{
	std::size_t p = 0;
	std::size_t n = 0;
	std::size_t star = std::string_view::npos;
	std::size_t resume = 0;
	while (n < name.size()) {
		if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == name[n])) {
			++p;
			++n;
		} else if (p < pattern.size() && pattern[p] == '*') {
			star = p++;
			resume = n;
		} else if (star != std::string_view::npos) {
			p = star + 1;
			n = ++resume;
		} else {
			return false;
		}
	}
	while (p < pattern.size() && pattern[p] == '*') {
		++p;
	}
	return p == pattern.size();
}

OFXGRIP_FXGRIP_NAMESPACE_END
