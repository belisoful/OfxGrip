// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/OfxHostServices.hpp>

#include <ofxgrip/ofx/Actions.hpp>
#include <ofxgrip/ofx/Descriptor.hpp>

#include "ofxImageEffect.h"
#include "ofxParam.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

// ---- the service implementations ----------------------------------------------------------------

struct OfxHostServices::Impl {
	explicit Impl(OfxHostServices& outer) : params(outer) {}

	class Params final : public ParameterService {
	public:
		explicit Params(OfxHostServices& o) : outer_(o) {}

		Error get(ParameterId id, Time time, Value& out) override { return read(id, time, true, out); }
		Error getCurrent(ParameterId id, Value& out) override { return read(id, 0.0, false, out); }
		Error set(ParameterId id, Time time, const Value& value) override { return write(id, time, true, value); }
		Error setCurrent(ParameterId id, const Value& value) override { return write(id, 0.0, false, value); }

		/*! Writes the values set outside an action again, inside the action the host sends
		    before a save. */
		void repeatOutsideWrites()
		{
			OutsideWrites writes;
			{
				std::lock_guard<std::mutex> lock(outsideMutex_);
				writes.swap(outside_);
			}
			for (const auto& [id, values] : writes) {
				const ParameterBinding* b = outer_.binding(id);
				for (const auto& [time, value] : values) {
					if (const Error e = store(b, time.value_or(0), time.has_value(), value)) {
						outer_.log().warning("A value set outside an action may be missing from the saved project: " + e.describe());
					}
				}
			}
		}

		/*! The host changed the parameter since, so its value stands. */
		void forgetOutsideWrites(ParameterId id)
		{
			std::lock_guard<std::mutex> lock(outsideMutex_);
			outside_.erase(id);
		}

		Error getFlags(ParameterId id, HostFlags& out) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			HostFlags flags = b->spec.hostFlags;
			flags.set(HostFlag::Hidden, b->properties.getInt(kOfxParamPropSecret, 0, 0) != 0);
			flags.set(HostFlag::Disabled, b->properties.getInt(kOfxParamPropEnabled, 1, 0) == 0);
			ApiEvent event(EventId::ApiGetFlags, id);
			event.spec = &b->spec;
			event.hostFlags = flags;
			outer_.bus().post(event);
			out = event.hostFlags;
			return Error::none();
		}

		Error setFlags(ParameterId id, HostFlags flags) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			ApiEvent pre(EventId::ApiSetFlagsPre, id);
			pre.spec = &b->spec;
			pre.hostFlags = flags;
			if (Error e = outer_.bus().post(pre)) {
				return e;
			}
			if (pre.result) {
				return Error::none();
			}
			if (Error e = b->properties.setInt(kOfxParamPropSecret, pre.hostFlags.has(HostFlag::Hidden) ? 1 : 0)) {
				return e;
			}
			if (Error e = b->properties.setInt(kOfxParamPropEnabled, pre.hostFlags.has(HostFlag::Disabled) ? 0 : 1)) {
				return e;
			}
			ApiEvent post(EventId::ApiSetFlags, id);
			post.spec = &b->spec;
			post.hostFlags = pre.hostFlags;
			outer_.bus().post(post);
			return Error::none();
		}

		Error getLabel(ParameterId id, std::string& out) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			ApiEvent event(EventId::ApiGetLabel, id);
			event.spec = &b->spec;
			event.label = b->properties.getString(kOfxPropLabel, b->spec.label, 0);
			outer_.bus().post(event);
			out = event.label;
			return Error::none();
		}

		Error setLabel(ParameterId id, std::string_view label) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			ApiEvent pre(EventId::ApiSetLabelPre, id);
			pre.spec = &b->spec;
			pre.label = std::string(label);
			if (Error e = outer_.bus().post(pre)) {
				return e;
			}
			if (pre.result) {
				return Error::none();
			}
			if (Error e = b->properties.setString(kOfxPropLabel, sanitizeLabel(pre.label, true))) {
				return e;
			}
			ApiEvent post(EventId::ApiSetLabel, id);
			post.spec = &b->spec;
			post.label = pre.label;
			outer_.bus().post(post);
			return Error::none();
		}

		Error setHint(ParameterId id, std::string_view hint) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			return b->properties.setString(kOfxParamPropHint, sanitizeLabel(std::string(hint), false));
		}

		Error setOptions(ParameterId id, const std::vector<ChoiceOption>& options) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			if (outer_.profile().has(Quirk::NoDynamicChoices) || outer_.profile().has(Quirk::ChoiceOptionsFrozenAfterDescribe)) {
				return Error::make(ErrorCode::Unsupported, "This host cannot change choice options after describe").with("parameter", b->spec.key);
			}
			ApiEvent pre(EventId::ApiSetOptionsPre, id);
			pre.spec = &b->spec;
			pre.options = options;
			if (Error e = outer_.bus().post(pre)) {
				return e;
			}
			if (pre.result) {
				return Error::none();
			}
			std::vector<std::string> labels;
			for (const ChoiceOption& o : pre.options) {
				labels.push_back(sanitizeLabel(o.label.empty() ? o.key : o.label, true));
			}
			if (Error e = b->properties.setStrings(kOfxParamPropChoiceOption, labels)) {
				return e;
			}
			ApiEvent post(EventId::ApiSetOptions, id);
			post.spec = &b->spec;
			post.options = pre.options;
			outer_.bus().post(post);
			return Error::none();
		}

		Error setRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) override
		{
			return postedRange(id, false, minimum, maximum);
		}

		Error setDisplayRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) override
		{
			return postedRange(id, true, minimum, maximum);
		}

		Error keyframeCount(ParameterId id, int& out) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			unsigned int n = 0;
			const OfxStatus s = outer_.suites().parameter->paramGetNumKeys(b->handle, &n);
			out = static_cast<int>(n);
			return statusToError(s, "paramGetNumKeys");
		}

		Error keyframeTime(ParameterId id, int index, Time& out) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			return statusToError(outer_.suites().parameter->paramGetKeyTime(b->handle, static_cast<unsigned int>(index), &out), "paramGetKeyTime");
		}

		Error deleteAllKeyframes(ParameterId id) override
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			if (outer_.isContextParameter(b->handle)) {
				return hostControlled(b->spec);
			}
			if (!canWrite()) {
				return wrongPhase();
			}
			return statusToError(outer_.suites().parameter->paramDeleteAllKeys(b->handle), "paramDeleteAllKeys");
		}

		bool canWrite() const override { return outer_.host().canWrite(); }
		const ParameterSpec* spec(ParameterId id) const override
		{
			const ParameterBinding* b = outer_.binding(id);
			return b == nullptr ? nullptr : &b->spec;
		}
		ParameterId idForKey(std::string_view key) const override
		{
			auto it = outer_.idsByKey_.find(std::string(key));
			return it == outer_.idsByKey_.end() ? kParameterIdNone : it->second;
		}
		std::vector<ParameterId> ids() const override { return outer_.orderedIds_; }


	private:
		Error notFound(ParameterId id) const { return Error::make(ErrorCode::NotFound, "No such parameter").with("parameter", std::to_string(id)); }
		Error wrongPhase() const
		{
			return Error::make(ErrorCode::WrongPhase, "Parameter writes are not allowed in this phase").with("phase", std::string(toString(outer_.phase())));
		}

		/*! A range write between `ApiSetRangePre`, whose observers may rewrite or veto it, and
		    `ApiSetRange`. */
		Error postedRange(ParameterId id, bool display, const std::vector<double>& minimum, const std::vector<double>& maximum)
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			ApiEvent pre(EventId::ApiSetRangePre, id);
			pre.spec = &b->spec;
			pre.display = display;
			pre.minimum = minimum;
			pre.maximum = maximum;
			if (Error e = outer_.bus().post(pre)) {
				return e;
			}
			if (Error e = display ? writeRange(id, kOfxParamPropDisplayMin, kOfxParamPropDisplayMax, pre.minimum, pre.maximum) : writeRange(id, kOfxParamPropMin, kOfxParamPropMax, pre.minimum, pre.maximum)) {
				return e;
			}
			ApiEvent post(EventId::ApiSetRange, id);
			post.spec = &b->spec;
			post.display = display;
			post.minimum = pre.minimum;
			post.maximum = pre.maximum;
			outer_.bus().post(post);
			return Error::none();
		}

		Error writeRange(ParameterId id, const char* minName, const char* maxName, const std::vector<double>& minimum, const std::vector<double>& maximum)
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			const int dims = b->spec.dimensions();
			const bool integer = b->spec.type == ParameterType::Int || b->spec.type == ParameterType::Random;
			for (int i = 0; i < dims; ++i) {
				const std::size_t d = static_cast<std::size_t>(i);
				if (d < minimum.size()) {
					Error e = integer ? b->properties.setInt(minName, static_cast<int>(minimum[d]), i) : b->properties.setDouble(minName, minimum[d], i);
					if (e) {
						return e;
					}
				}
				if (d < maximum.size()) {
					Error e = integer ? b->properties.setInt(maxName, static_cast<int>(maximum[d]), i) : b->properties.setDouble(maxName, maximum[d], i);
					if (e) {
						return e;
					}
				}
			}
			return Error::none();
		}

		Error read(ParameterId id, Time time, bool timed, Value& out)
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			const OfxParameterSuiteV1* suite = outer_.suites().parameter;
			OfxStatus status = kOfxStatOK;
			Value value;
			switch (b->spec.dimensions()) {
			case 1: {
				if (b->spec.type == ParameterType::Int || b->spec.type == ParameterType::Random || b->spec.type == ParameterType::Menu || b->spec.type == ParameterType::Presets) {
					int v = 0;
					status = timed ? suite->paramGetValueAtTime(b->handle, time, &v) : suite->paramGetValue(b->handle, &v);
					value = Value(v);
				} else if (b->spec.type == ParameterType::Toggle || b->spec.type == ParameterType::Switch) {
					int v = 0;
					status = timed ? suite->paramGetValueAtTime(b->handle, time, &v) : suite->paramGetValue(b->handle, &v);
					value = Value(v != 0);
				} else {
					double v = 0;
					status = timed ? suite->paramGetValueAtTime(b->handle, time, &v) : suite->paramGetValue(b->handle, &v);
					value = Value(v);
				}
				break;
			}
			case 2: {
				double x = 0;
				double y = 0;
				status = timed ? suite->paramGetValueAtTime(b->handle, time, &x, &y) : suite->paramGetValue(b->handle, &x, &y);
				value = Value(Point2D{x, y});
				break;
			}
			case 3: {
				double a = 0;
				double c = 0;
				double d = 0;
				status = timed ? suite->paramGetValueAtTime(b->handle, time, &a, &c, &d) : suite->paramGetValue(b->handle, &a, &c, &d);
				value = b->spec.type == ParameterType::RGB ? Value(RGB{a, c, d}) : Value(Point3D{a, c, d});
				break;
			}
			case 4: {
				double r = 0;
				double g = 0;
				double bl = 0;
				double al = 0;
				status = timed ? suite->paramGetValueAtTime(b->handle, time, &r, &g, &bl, &al) : suite->paramGetValue(b->handle, &r, &g, &bl, &al);
				value = Value(RGBA{r, g, bl, al});
				break;
			}
			default: {
				const char* ofxType = ofxParameterTypeFor(b->spec.type, outer_.profile());
				if (ofxType != nullptr && std::string_view(ofxType) == kOfxParamTypeChoice && b->spec.type == ParameterType::FontMenu) {
					// The host keeps an index; the value is the family the index names.
					int index = 0;
					status = timed ? suite->paramGetValueAtTime(b->handle, time, &index) : suite->paramGetValue(b->handle, &index);
					value = Value(b->properties.getString(kOfxParamPropChoiceOption, std::string(), index));
				} else if (ofxType != nullptr && (std::string_view(ofxType) == kOfxParamTypeString || std::string_view(ofxType) == kOfxParamTypeCustom || std::string_view(ofxType) == kOfxParamTypeStrChoice)) {
					char* s = nullptr;
					status = timed ? suite->paramGetValueAtTime(b->handle, time, &s) : suite->paramGetValue(b->handle, &s);
					value = Value(std::string(s == nullptr ? "" : s));
				} else {
					return Error::make(ErrorCode::Unsupported, "The parameter carries no value").with("parameter", b->spec.key);
				}
				break;
			}
			}
			if (Error e = statusToError(status, "paramGetValue")) {
				return e.with("parameter", b->spec.key);
			}
			ApiEvent event(EventId::ApiGetValue, id);
			event.spec = &b->spec;
			event.time = time;
			event.value = std::move(value);
			outer_.bus().post(event);
			out = std::move(event.value);
			return Error::none();
		}

		static Error hostControlled(const ParameterSpec& spec)
		{
			return Error::make(ErrorCode::Unsupported, "The host controls this parameter; an effect only reads it").with("parameter", spec.key);
		}

		Error write(ParameterId id, Time time, bool timed, const Value& value)
		{
			const ParameterBinding* b = outer_.binding(id);
			if (b == nullptr) {
				return notFound(id);
			}
			if (!canWrite()) {
				return wrongPhase().with("parameter", b->spec.key);
			}
			if (outer_.isContextParameter(b->handle)) {
				return hostControlled(b->spec);
			}
			ApiEvent pre(EventId::ApiSetValuePre, id);
			pre.spec = &b->spec;
			pre.time = time;
			pre.value = value;
			if (Error e = outer_.bus().post(pre)) {
				return e;
			}
			if (pre.result) {
				return Error::none();
			}
			const Value& v = pre.value;
			if (Error e = store(b, time, timed, v)) {
				return e;
			}
			noteWrite(id, timed ? std::optional<Time>(time) : std::nullopt, v);
			ApiEvent post(EventId::ApiSetValue, id);
			post.spec = &b->spec;
			post.time = time;
			post.value = v;
			outer_.bus().post(post);
			return Error::none();
		}

		/*! Q-RESOLVE-047: a value set outside an action, such as from the plug-in's window, stays
		    out of the saved project. It is kept until the sync that precedes a save. A write
		    inside an action replaces it. */
		void noteWrite(ParameterId id, std::optional<Time> time, const Value& value)
		{
			if (!outer_.profile().has(Quirk::OutsideWritesNotSaved)) {
				return;
			}
			const bool outside = outer_.phase() == Phase::None;
			{
				std::lock_guard<std::mutex> lock(outsideMutex_);
				std::vector<std::pair<std::optional<Time>, Value>>& writes = outside_[id];
				std::erase_if(writes, [&](const auto& write) { return write.first == time; });
				if (outside) {
					writes.emplace_back(time, value);
				}
			}
			if (outside) {
				outer_.requestSync();
			}
		}

		/*! Sets the value through the suite, with no event and no phase check. */
		Error store(const ParameterBinding* b, Time time, bool timed, const Value& v)
		{
			const OfxParameterSuiteV1* suite = outer_.suites().parameter;
			const WriteScope writing(outer_, b->spec.id);
			OfxStatus status = kOfxStatOK;
			switch (b->spec.dimensions()) {
			case 1:
				if (b->spec.type == ParameterType::Int || b->spec.type == ParameterType::Random || b->spec.type == ParameterType::Menu || b->spec.type == ParameterType::Presets
				    || b->spec.type == ParameterType::Toggle || b->spec.type == ParameterType::Switch) {
					const int i = v.toInt(0);
					status = timed ? suite->paramSetValueAtTime(b->handle, time, i) : suite->paramSetValue(b->handle, i);
				} else {
					const double d = v.toDouble(0.0);
					status = timed ? suite->paramSetValueAtTime(b->handle, time, d) : suite->paramSetValue(b->handle, d);
				}
				break;
			case 2: {
				const Point2D p = v.tryAs<Point2D>() ? v.as<Point2D>() : Point2D{};
				status = timed ? suite->paramSetValueAtTime(b->handle, time, p.x, p.y) : suite->paramSetValue(b->handle, p.x, p.y);
				break;
			}
			case 3: {
				double a = 0;
				double c = 0;
				double d = 0;
				if (const RGB* rgb = v.tryAs<RGB>()) {
					a = rgb->r;
					c = rgb->g;
					d = rgb->b;
				} else if (const Point3D* p = v.tryAs<Point3D>()) {
					a = p->x;
					c = p->y;
					d = p->z;
				}
				status = timed ? suite->paramSetValueAtTime(b->handle, time, a, c, d) : suite->paramSetValue(b->handle, a, c, d);
				break;
			}
			case 4: {
				const RGBA c = v.tryAs<RGBA>() ? v.as<RGBA>() : RGBA{};
				status = timed ? suite->paramSetValueAtTime(b->handle, time, c.r, c.g, c.b, c.a) : suite->paramSetValue(b->handle, c.r, c.g, c.b, c.a);
				break;
			}
			default: {
				const std::string s = v.tryAs<std::string>() ? v.as<std::string>() : v.toString();
				const char* ofxType = ofxParameterTypeFor(b->spec.type, outer_.profile());
				if (b->spec.type == ParameterType::FontMenu && ofxType != nullptr && std::string_view(ofxType) == kOfxParamTypeChoice) {
					const std::vector<std::string> families = b->properties.getStrings(kOfxParamPropChoiceOption);
					const auto found = std::find(families.begin(), families.end(), s);
					if (found == families.end()) {
						return Error::make(ErrorCode::Value, "The font is not in the menu").with("parameter", b->spec.key).with("font", s);
					}
					const int index = static_cast<int>(found - families.begin());
					status = timed ? suite->paramSetValueAtTime(b->handle, time, index) : suite->paramSetValue(b->handle, index);
					if (status == kOfxStatOK && b->familyHandle != nullptr) {
						suite->paramSetValue(b->familyHandle, s.c_str());
					}
					break;
				}
				status = timed ? suite->paramSetValueAtTime(b->handle, time, s.c_str()) : suite->paramSetValue(b->handle, s.c_str());
				break;
			}
			}
			if (Error e = statusToError(status, "paramSetValue")) {
				return e.with("parameter", b->spec.key);
			}
			return Error::none();
		}

		OfxHostServices& outer_;
		std::mutex outsideMutex_;
		/*! The last value set outside an action for each time, or for no time, in the order of the
		    writes: an untimed write after a keyframe can replace it. */
		using OutsideWrites = std::map<ParameterId, std::vector<std::pair<std::optional<Time>, Value>>>;
		OutsideWrites outside_;
	};

	Params params;
	std::vector<Subscription> subscriptions;
};

OfxHostServices::OfxHostServices(const Suites& suites,
                                 const HostProfile& profile,
                                 const EffectManifest& manifest,
                                 Identity identity,
                                 EventBus& bus,
                                 LogService& logger,
                                 OfxImageEffectHandle instance)
: profile_(profile), manifest_(manifest), identity_(std::move(identity)), bus_(bus), logger_(logger), host_(suites, profile, identity_.pluginId, logger, instance), impl_(std::make_unique<Impl>(*this))
{
	EditScope::Hooks hooks;
	hooks.begin = [this](std::string_view name) {
		return host_.beginEdit(name);
	};
	hooks.end = [this]() {
		return host_.endEdit();
	};
	hooks.flush = [this]() {
		if (flush_) {
			flush_();
			return;
		}
		PlainEvent event(EventId::Flush);
		bus_.post(event);
		host_.state().commit();
	};
	EditScope::setHooks(*this, std::move(hooks));
	if (profile_.has(Quirk::OutsideWritesNotSaved)) {
		// After the extensions, whose own writes during the sync then stand.
		impl_->subscriptions.push_back(bus_.subscribe(EventId::SyncPrivateData, std::numeric_limits<int>::max(), [this](Event&) {
			impl_->params.repeatOutsideWrites();
		}));
		impl_->subscriptions.push_back(bus_.subscribe(EventId::InstanceChanged, std::numeric_limits<int>::min(), [this](Event& event) {
			// The adapter drops the reports of the plug-in's own writes, so any other reason is the host's.
			const auto& change = static_cast<const ChangeEvent&>(event);
			if (change.reason != ChangeReason::TimeChanged) {
				impl_->params.forgetOutsideWrites(change.parameter);
			}
		}));
	}
}

OfxHostServices::~OfxHostServices()
{
	EditScope::setHooks(*this, {});
}

ParameterService& OfxHostServices::parameters()
{
	return impl_->params;
}

PersistenceService& OfxHostServices::persistence()
{
	return host_.state();
}

FeedbackService& OfxHostServices::feedback()
{
	return host_.feedback();
}

ThreadingService& OfxHostServices::threading()
{
	return host_.threading();
}

TimeService& OfxHostServices::time()
{
	return host_.time();
}

PathService& OfxHostServices::paths()
{
	return host_.paths();
}

Error OfxHostServices::bind()
{
	if (Error e = host_.bindParameterSet()) {
		return e;
	}
	bindings_.clear();
	orderedIds_.clear();
	idsByKey_.clear();
	std::vector<ParameterSpec> flat = manifest_.flattenedParameters();
	for (ParameterSpec& extra : frameworkParameters(manifest_, debugAllowed_)) {
		flat.push_back(std::move(extra));
	}
	for (ParameterSpec& spec : flat) {
		if (ofxParameterTypeFor(spec.type, profile_) == nullptr) {
			continue;
		}
		OfxParamHandle handle = nullptr;
		OfxPropertySetHandle props = nullptr;
		if (suites().parameter->paramGetHandle(paramSet(), spec.key.c_str(), &handle, &props) != kOfxStatOK || handle == nullptr) {
			logger_.debug("Parameter not found on the instance: " + spec.key);
			continue;
		}
		ParameterBinding binding;
		binding.spec = spec;
		binding.handle = handle;
		binding.properties = PropertySet(suites().property, props);
		if (spec.type == ParameterType::FontMenu && std::string_view(ofxParameterTypeFor(spec.type, profile_)) == kOfxParamTypeChoice) {
			OfxParamHandle family = nullptr;
			const std::string familyName = fontFamilyParameterName(spec.key);
			if (suites().parameter->paramGetHandle(paramSet(), familyName.c_str(), &family, nullptr) == kOfxStatOK) {
				binding.familyHandle = family;
			}
		}
		idsByKey_[spec.key] = spec.id;
		orderedIds_.push_back(spec.id);
		bindings_[spec.id] = std::move(binding);
	}
	context_ = manifest_.identity.kind;
	EffectKind stated = context_;
	if (parseOfxContext(instanceProperties().getString(kOfxImageEffectPropContext, std::string(), 0), stated) && manifest_.supportsContext(stated)) {
		context_ = stated;
	}
	host_.bindContextParameter(context_);
	inputClips_ = manifest_.clipsFor(context_);
	std::vector<std::string> names;
	for (const ClipSpec& clip : inputClips_) {
		names.push_back(clip.name);
	}
	host_.bindClips(names);
	// The state needs the page: Q-RESOLVE-042.
	host_.setResolvePage(readCreateInstanceArgs(instanceProperties()).resolvePage);
	host_.bindState();
	return Error::none();
}

namespace {

std::string fontMenuFamily(const Suites& suites, const ParameterBinding& b)
{
	int index = 0;
	if (suites.parameter->paramGetValue(b.handle, &index) != kOfxStatOK) {
		return std::string();
	}
	return b.properties.getString(kOfxParamPropChoiceOption, std::string(), index);
}

std::string storedFontFamily(const Suites& suites, const ParameterBinding& b)
{
	char* text = nullptr;
	if (suites.parameter->paramGetValue(b.familyHandle, &text) != kOfxStatOK || text == nullptr) {
		return std::string();
	}
	return std::string(text);
}

}  // namespace

void OfxHostServices::recordFontFamily(ParameterId id)
{
	const ParameterBinding* b = binding(id);
	if (b == nullptr || b->familyHandle == nullptr) {
		return;
	}
	const std::string family = fontMenuFamily(suites(), *b);
	if (family.empty() || family == storedFontFamily(suites(), *b)) {
		return;
	}
	suites().parameter->paramSetValue(b->familyHandle, family.c_str());
}

void OfxHostServices::repairFontMenus()
{
	for (const auto& [id, b] : bindings_) {
		if (b.familyHandle == nullptr) {
			continue;
		}
		const std::string stored = storedFontFamily(suites(), b);
		if (stored.empty()) {
			recordFontFamily(id);
			continue;
		}
		const std::vector<std::string> families = b.properties.getStrings(kOfxParamPropChoiceOption);
		const auto found = std::find(families.begin(), families.end(), stored);
		if (found == families.end()) {
			logger_.warning("The font family " + stored + " of " + b.spec.key + " is not installed");
			continue;
		}
		const int index = static_cast<int>(found - families.begin());
		int current = -1;
		suites().parameter->paramGetValue(b.handle, &current);
		if (current != index) {
			const WriteScope scope(*this, id);
			suites().parameter->paramSetValue(b.handle, index);
		}
	}
}

const ParameterBinding* OfxHostServices::binding(ParameterId id) const noexcept
{
	auto it = bindings_.find(id);
	return it == bindings_.end() ? nullptr : &it->second;
}

OFXGRIP_NAMESPACE_END
