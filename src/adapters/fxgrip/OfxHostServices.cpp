// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/OfxHostServices.hpp>

#include <ofxgrip/adapters/fxgrip/Descriptor.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>
#include <ofxgrip/ofx/effect/ParamSet.hpp>

#include "ofxParam.h"

#include <algorithm>
#include <optional>
#include <utility>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

ParamHandle handleOf(const ParameterBinding& b)
{
	return {b.spec.key, b.spec.id};
}

/*! The hidden string that keeps a font menu's family, or a handle without an ID. */
ParamHandle familyOf(const ParamSet& params, const ParameterBinding& b)
{
	const std::string name = fontFamilyParameterName(b.spec.key);
	const ParamDeclaration* declaration = b.spec.type == ParameterType::FontMenu ? params.declaration(std::string_view(name)) : nullptr;
	return declaration == nullptr ? ParamHandle{name} : ParamHandle{name, declaration->id};
}

/*! The families of a font menu, in its order. The host keeps the entries of its description, which
    can be older than the system's list. Resolve's Fusion page states none while it creates the
    instance, and the declared ones stand in (Q-RESOLVE-049). */
std::vector<std::string> familiesOf(const ParamSet& params, const ParameterBinding& b)
{
	std::vector<std::string> families = b.properties.getStrings(kOfxParamPropChoiceOption);
	if (const ParamDeclaration* menu = params.declaration(b.spec.id); families.empty() && menu != nullptr) {
		for (const ChoiceEntry& entry : menu->options) {
			families.push_back(entry.label);
		}
	}
	return families;
}

std::string familyAt(const ParamSet& params, const ParameterBinding& b, int index)
{
	const std::vector<std::string> families = familiesOf(params, b);
	return index >= 0 && static_cast<std::size_t>(index) < families.size() ? families[static_cast<std::size_t>(index)] : std::string();
}

/*! The value in the kind the parameter holds. A value of another kind becomes zero or text. */
Value fitted(const ParamDeclaration& param, const Value& value)
{
	const int dimensions = paramDimensions(param.type);
	if (dimensions == 0) {
		return value.is<std::string>() ? value : Value(value.toString());
	}
	if (detail::valueNumbers(value).size() == static_cast<std::size_t>(dimensions)) {
		return value;
	}
	switch (dimensions) {
	case 1: return Value(0.0);
	case 2: return Value(Point2D{});
	case 3: return Value(Point3D{});
	default: return Value(RGBA{});
	}
}

std::vector<ChoiceEntry> entriesOf(const std::vector<ChoiceOption>& options)
{
	std::vector<ChoiceEntry> entries;
	for (const ChoiceOption& option : options) {
		entries.push_back({option.label.empty() ? option.key : option.label, option.key, std::nullopt});
	}
	return entries;
}

std::vector<ChoiceOption> optionsOf(const std::vector<ChoiceEntry>& entries)
{
	std::vector<ChoiceOption> options;
	for (const ChoiceEntry& entry : entries) {
		options.push_back({entry.value, entry.label});
	}
	return options;
}

}  // namespace

// ---- the events ---------------------------------------------------------------------------------

/*! Posts the `Api…` events of the instance's parameter traffic, whoever causes it, and keeps a font
    menu's value the name of a family where the host stores an index. */
class OfxHostServices::Traffic final : public ParamObserver {
public:
	explicit Traffic(OfxHostServices& owner) : owner_(owner) {}

	Error beforeWrite(const ParamDeclaration& param, std::optional<Time> time, Value& value, bool& answered) override
	{
		const ParameterBinding* b = owner_.binding(param.id);
		if (b == nullptr) {
			return Error::none();
		}
		ApiEvent event(EventId::ApiSetValuePre, param.id);
		event.spec = &b->spec;
		event.time = time.value_or(0);
		event.value = std::move(value);
		if (Error e = owner_.bus_.post(event)) {
			return e;
		}
		answered = event.result.has_value();
		value = std::move(event.value);
		if (answered || !indexed(param, *b)) {
			value = fitted(param, value);
			return Error::none();
		}
		const std::string family = value.is<std::string>() ? value.as<std::string>() : value.toString();
		const std::vector<std::string> families = familiesOf(owner_.effect_.params(), *b);
		const auto found = std::find(families.begin(), families.end(), family);
		if (found == families.end()) {
			return Error::make(ErrorCode::Value, "The font is not in the menu").with("parameter", b->spec.key).with("font", family);
		}
		value = Value(static_cast<int>(found - families.begin()));
		return Error::none();
	}

	void afterWrite(const ParamDeclaration& param, std::optional<Time> time, const Value& value) override
	{
		const ParameterBinding* b = owner_.binding(param.id);
		if (b == nullptr) {
			return;
		}
		ApiEvent event(EventId::ApiSetValue, param.id);
		event.spec = &b->spec;
		event.time = time.value_or(0);
		event.value = value;
		if (indexed(param, *b)) {
			event.value = Value(familyAt(owner_.effect_.params(), *b, value.toInt(0)));
			if (const ParamHandle family = familyOf(owner_.effect_.params(), *b)) {
				owner_.effect_.params().write(family.id, std::nullopt, event.value);
			}
		}
		owner_.bus_.post(event);
	}

	void afterRead(const ParamDeclaration& param, std::optional<Time> time, Value& value) override
	{
		const ParameterBinding* b = owner_.binding(param.id);
		if (b == nullptr) {
			return;
		}
		ApiEvent event(EventId::ApiGetValue, param.id);
		event.spec = &b->spec;
		event.time = time.value_or(0);
		event.value = indexed(param, *b) ? Value(familyAt(owner_.effect_.params(), *b, value.toInt(0))) : std::move(value);
		owner_.bus_.post(event);
		value = std::move(event.value);
	}

	Error beforeControlChange(const ParamDeclaration& param, ParamControlChange& change, bool& answered) override
	{
		const ParameterBinding* b = owner_.binding(param.id);
		if (b == nullptr) {
			return Error::none();
		}
		ApiEvent event(eventOf(change, true), param.id);
		fill(event, *b, change);
		if (Error e = owner_.bus_.post(event)) {
			return e;
		}
		answered = event.result.has_value() && !change.range;
		if (change.label) {
			change.label = event.label;
		}
		if (change.secret || change.enabled) {
			change.secret = event.hostFlags.has(HostFlag::Hidden);
			change.enabled = !event.hostFlags.has(HostFlag::Disabled);
		}
		if (change.options) {
			change.options = entriesOf(event.options);
		}
		if (change.range) {
			change.range->low = event.minimum;
			change.range->high = event.maximum;
		}
		return Error::none();
	}

	void afterControlChange(const ParamDeclaration& param, const ParamControlChange& change) override
	{
		if (const ParameterBinding* b = owner_.binding(param.id)) {
			ApiEvent event(eventOf(change, false), param.id);
			fill(event, *b, change);
			owner_.bus_.post(event);
		}
	}

	void afterControlRead(const ParamDeclaration& param, ParamControlChange& read) override
	{
		const ParameterBinding* b = owner_.binding(param.id);
		if (b == nullptr) {
			return;
		}
		ApiEvent event(read.label ? EventId::ApiGetLabel : EventId::ApiGetFlags, param.id);
		fill(event, *b, read);
		owner_.bus_.post(event);
		if (read.label) {
			read.label = event.label;
			return;
		}
		read.secret = event.hostFlags.has(HostFlag::Hidden);
		read.enabled = !event.hostFlags.has(HostFlag::Disabled);
	}

private:
	static bool indexed(const ParamDeclaration& param, const ParameterBinding& b) { return b.spec.type == ParameterType::FontMenu && param.type == ParamType::Choice; }

	static EventId eventOf(const ParamControlChange& change, bool before)
	{
		if (change.label) {
			return before ? EventId::ApiSetLabelPre : EventId::ApiSetLabel;
		}
		if (change.options) {
			return before ? EventId::ApiSetOptionsPre : EventId::ApiSetOptions;
		}
		if (change.range) {
			return before ? EventId::ApiSetRangePre : EventId::ApiSetRange;
		}
		return before ? EventId::ApiSetFlagsPre : EventId::ApiSetFlags;
	}

	static void fill(ApiEvent& event, const ParameterBinding& b, const ParamControlChange& change)
	{
		event.spec = &b.spec;
		event.label = change.label.value_or(std::string());
		if (change.secret || change.enabled) {
			event.hostFlags = b.spec.hostFlags;
			event.hostFlags.set(HostFlag::Hidden, change.secret ? *change.secret : b.properties.getInt(kOfxParamPropSecret, 0, 0) != 0);
			event.hostFlags.set(HostFlag::Disabled, change.enabled ? !*change.enabled : b.properties.getInt(kOfxParamPropEnabled, 1, 0) == 0);
		}
		if (change.options) {
			event.options = optionsOf(*change.options);
		}
		if (change.range) {
			event.display = change.range->display;
			event.minimum = change.range->low;
			event.maximum = change.range->high;
		}
	}

	OfxHostServices& owner_;
};

// ---- the parameters by ID -----------------------------------------------------------------------

class OfxHostServices::Params final : public ParameterService {
public:
	explicit Params(OfxHostServices& owner) : owner_(owner) {}

	Error get(ParameterId id, Time time, Value& out) override { return read(id, time, out); }
	Error getCurrent(ParameterId id, Value& out) override { return read(id, std::nullopt, out); }
	Error set(ParameterId id, Time time, const Value& value) override
	{
		return with(id, [&](const ParameterBinding&) { return set_().write(id, time, value); });
	}
	Error setCurrent(ParameterId id, const Value& value) override
	{
		return with(id, [&](const ParameterBinding&) { return set_().write(id, std::nullopt, value); });
	}

	Value defaultValue(const ParameterSpec& spec) const override
	{
		const Point2D* fraction = spec.fractionalDefault ? spec.defaultValue.tryAs<Point2D>() : nullptr;
		if (fraction == nullptr) {
			return spec.defaultValue;
		}
		const Point2D size = owner_.host_.time().projectSize();
		const Point2D offset = owner_.host_.time().projectOffset();
		return Value(Point2D{fraction->x * size.x + offset.x, fraction->y * size.y + offset.y});
	}

	Error getFlags(ParameterId id, HostFlags& out) override
	{
		return with(id, [&](const ParameterBinding& b) {
			bool secret = false;
			bool enabled = true;
			if (Error e = set_().flags(handleOf(b), secret, enabled)) {
				return e;
			}
			out = b.spec.hostFlags;
			out.set(HostFlag::Hidden, secret);
			out.set(HostFlag::Disabled, !enabled);
			return Error::none();
		});
	}
	Error setFlags(ParameterId id, HostFlags flags) override
	{
		return with(id, [&](const ParameterBinding& b) { return set_().setFlags(handleOf(b), flags.has(HostFlag::Hidden), !flags.has(HostFlag::Disabled)); });
	}
	Error getLabel(ParameterId id, std::string& out) override
	{
		return with(id, [&](const ParameterBinding& b) { return set_().label(handleOf(b), out); });
	}
	Error setLabel(ParameterId id, std::string_view label) override
	{
		return with(id, [&](const ParameterBinding& b) { return set_().setLabel(handleOf(b), std::string(label)); });
	}
	Error setHint(ParameterId id, std::string_view hint) override
	{
		return with(id, [&](const ParameterBinding& b) { return b.properties.setString(kOfxParamPropHint, sanitizeLabel(std::string(hint), false)); });
	}
	Error setOptions(ParameterId id, const std::vector<ChoiceOption>& options) override
	{
		return with(id, [&](const ParameterBinding& b) { return set_().setOptions(handleOf(b), entriesOf(options)); });
	}
	Error setRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) override
	{
		return with(id, [&](const ParameterBinding&) { return set_().writeRange(id, false, minimum, maximum); });
	}
	Error setDisplayRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) override
	{
		return with(id, [&](const ParameterBinding&) { return set_().writeRange(id, true, minimum, maximum); });
	}
	Error keyframeCount(ParameterId id, int& out) override
	{
		return with(id, [&](const ParameterBinding& b) {
			unsigned count = 0;
			const Error e = set_().keyCount(handleOf(b), count);
			out = static_cast<int>(count);
			return e;
		});
	}
	Error keyframeTime(ParameterId id, int index, Time& out) override
	{
		return with(id, [&](const ParameterBinding& b) { return ParameterApiV1(owner_.suites()).keyTime(b.handle, static_cast<unsigned>(index), out); });
	}
	Error deleteAllKeyframes(ParameterId id) override
	{
		return with(id, [&](const ParameterBinding& b) { return set_().deleteAllKeys(handleOf(b)); });
	}

	bool canWrite() const override { return owner_.host_.canWrite(); }
	const ParameterSpec* spec(ParameterId id) const override
	{
		const ParameterBinding* b = owner_.binding(id);
		return b == nullptr ? nullptr : &b->spec;
	}
	ParameterId idForKey(std::string_view key) const override
	{
		const auto it = owner_.idsByKey_.find(std::string(key));
		return it == owner_.idsByKey_.end() ? kParameterIdNone : it->second;
	}
	std::vector<ParameterId> ids() const override { return owner_.orderedIds_; }

private:
	ParamSet& set_() const { return owner_.effect_.params(); }

	template <typename Work>
	Error with(ParameterId id, const Work& work) const
	{
		const ParameterBinding* b = owner_.binding(id);
		return b == nullptr ? Error::make(ErrorCode::NotFound, "No such parameter").with("parameter", std::to_string(id)) : work(*b);
	}

	Error read(ParameterId id, std::optional<Time> time, Value& out) const
	{
		return with(id, [&](const ParameterBinding& b) {
			if (id != kParameterIdInstanceState) {
				return set_().read(id, time, out);
			}
			// The state belongs to the host's side of the instance, so no declaration describes it.
			char* text = nullptr;
			if (Error e = ParameterApiV1(owner_.suites()).get(b.handle, &text)) {
				return e;
			}
			out = Value(std::string(text != nullptr ? text : ""));
			return Error::none();
		});
	}

	OfxHostServices& owner_;
};

// ---- the services -------------------------------------------------------------------------------

OfxHostServices::OfxHostServices(ImageEffect& instance, const EffectManifest& manifest, Identity identity, EventBus& bus, const std::vector<ParameterSpec>& parameters)
: effect_(instance), host_(instance.host()), manifest_(manifest), identity_(std::move(identity)), bus_(bus), inputClips_(manifest.clipsFor(instance.context())), params_(std::make_unique<Params>(*this)), traffic_(std::make_unique<Traffic>(*this))
{
	const ParamSet& set = instance.params();
	for (const ParameterSpec& spec : parameters) {
		ParameterBinding binding;
		binding.spec = spec;
		if (spec.id == kParameterIdInstanceState) {
			binding.handle = host_.findParameter(spec.key, &binding.properties);
		} else {
			binding.handle = set.raw(handleOf(binding));
			binding.properties = set.properties(handleOf(binding));
		}
		if (binding.handle == nullptr) {
			continue;
		}
		idsByKey_[spec.key] = spec.id;
		orderedIds_.push_back(spec.id);
		bindings_[spec.id] = std::move(binding);
	}
	instance.params().addObserver(*traffic_);

	EditScope::Hooks hooks;
	hooks.begin = [this](std::string_view name) { return host_.beginEdit(name); };
	hooks.end = [this] { return host_.endEdit(); };
	hooks.flush = [this] {
		if (const Error e = effect_.flush()) {
			host_.log().warning("The instance state was not saved: " + e.describe());
		}
	};
	EditScope::setHooks(*this, std::move(hooks));
}

OfxHostServices::~OfxHostServices()
{
	EditScope::setHooks(*this, {});
}

ParameterService& OfxHostServices::parameters()
{
	return *params_;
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

void OfxHostServices::recordFontFamily(ParameterId id)
{
	const ParameterBinding* b = binding(id);
	const ParamHandle family = b == nullptr ? ParamHandle{} : familyOf(effect_.params(), *b);
	if (!family) {
		return;
	}
	int index = 0;
	Value stored;
	if (ParameterApiV1(suites()).get(b->handle, &index) || effect_.params().read(family.id, std::nullopt, stored)) {
		return;
	}
	const std::string current = familyAt(effect_.params(), *b, index);
	if (!current.empty() && stored != Value(current)) {
		effect_.params().write(family.id, std::nullopt, Value(current));
	}
}

void OfxHostServices::repairFontMenus()
{
	for (const auto& [id, b] : bindings_) {
		const ParamHandle family = familyOf(effect_.params(), b);
		Value value;
		if (!family || effect_.params().read(family.id, std::nullopt, value)) {
			continue;
		}
		const std::string stored = value.is<std::string>() ? value.as<std::string>() : std::string();
		if (stored.empty()) {
			recordFontFamily(id);
			continue;
		}
		const std::vector<std::string> families = familiesOf(effect_.params(), b);
		const auto found = std::find(families.begin(), families.end(), stored);
		if (found == families.end()) {
			log().warning("The font family " + stored + " of " + b.spec.key + " is not installed");
			continue;
		}
		const int index = static_cast<int>(found - families.begin());
		const ParameterApiV1 api(suites());
		int current = -1;
		if (api.get(b.handle, &current) || current != index) {
			const WriteScope scope(*this, id);
			if (Error e = api.set(b.handle, index)) {
				log().warning("The font menu " + b.spec.key + " was not pointed at its family: " + e.describe());
			}
		}
	}
}

const ParameterBinding* OfxHostServices::binding(ParameterId id) const noexcept
{
	const auto it = bindings_.find(id);
	return it == bindings_.end() ? nullptr : &it->second;
}

OFXGRIP_FXGRIP_NAMESPACE_END
