// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/Parameters.hpp>

#include <ofxgrip/adapters/aegrip/EffectDescriptor.hpp>
#include <ofxgrip/adapters/aegrip/SystemServices.hpp>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>
#include <tuple>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! The largest whole number up to which a 32-bit float holds every whole number. After Effects stores a
    slider's limits as 32-bit floats, and a declaration has to fit both hosts. */
constexpr double kExactFloatLimit = 16777216.0;
/*! A control's longest side. */
constexpr int kMostControlPixels = 4096;

Error problem(const ParamSpec& spec, std::string why)
{
	return Error::make(ErrorCode::InvalidParameter, "The effect's parameters are declared incorrectly.", std::move(why))
		.with("id", std::to_string(spec.id))
		.with("name", spec.name);
}

/*! Whether a popup's place without an entry is seen for the first time. The render threads ask too. */
bool isNewStrayPlace(const ParamSpec& spec, int place)
{
	static constexpr std::size_t kMost = 256;
	static std::mutex mutex;
	static std::set<std::tuple<ParameterId, std::string, int>> known;
	const std::lock_guard lock(mutex);
	return known.size() < kMost && known.emplace(spec.id, spec.name, place).second;
}

bool isFinite(const Value& value) noexcept
{
	if (const double* number = value.tryAs<double>()) {
		return std::isfinite(*number);
	}
	if (const Point2D* point = value.tryAs<Point2D>()) {
		return std::isfinite(point->x) && std::isfinite(point->y);
	}
	if (const Point3D* point = value.tryAs<Point3D>()) {
		return std::isfinite(point->x) && std::isfinite(point->y) && std::isfinite(point->z);
	}
	if (const RGB* color = value.tryAs<RGB>()) {
		return std::isfinite(color->r) && std::isfinite(color->g) && std::isfinite(color->b);
	}
	return true;
}

void checkSlider(const ParamSpec& spec, std::vector<Error>& problems)
{
	if (!std::isfinite(spec.min) || !std::isfinite(spec.max) || !(spec.min < spec.max)) {
		problems.push_back(problem(spec, "the range is empty or not finite"));
		return;
	}
	if (!(spec.sliderMin < spec.sliderMax) || spec.sliderMin < spec.min || spec.sliderMax > spec.max) {
		problems.push_back(problem(spec, "the slider's range is empty or leaves the parameter's range"));
	}
	const double value = spec.defaultValue.toDouble(std::nan(""));
	if (!(value >= spec.min && value <= spec.max)) {
		problems.push_back(problem(spec, "the default lies outside the range"));
	}
	if (spec.precision < 0 || spec.precision > 4) {
		problems.push_back(problem(spec, "the precision is not 0 to 4 decimals"));
	}
	if (spec.integer && (spec.min != std::floor(spec.min) || spec.max != std::floor(spec.max))) {
		problems.push_back(problem(spec, "the range of an integer slider has a fraction"));
	}
	if (spec.integer && (spec.min < -kExactFloatLimit || spec.max > kExactFloatLimit)) {
		problems.push_back(problem(spec, "the range of an integer slider passes 16777216, where After Effects loses whole numbers"));
	}
}

void checkPopup(const ParamSpec& spec, std::vector<Error>& problems)
{
	std::set<std::string_view> keys;
	for (const PopupEntry& entry : spec.entries) {
		if (entry.isSeparator()) {
			continue;
		}
		if (entry.key.empty() || entry.label.empty()) {
			problems.push_back(problem(spec, "a popup entry has no key or no label"));
		} else if (!keys.insert(entry.key).second) {
			problems.push_back(problem(spec, "two popup entries have the key " + entry.key));
		}
		// After Effects takes the labels as one text with this mark between them, and reads "(-" as a separator.
		if (entry.label.find('|') != std::string::npos || entry.label.substr(0, 2) == "(-") {
			problems.push_back(problem(spec, "the label \"" + entry.label + "\" holds a mark that After Effects reads as part of the menu"));
		}
	}
	if (keys.empty()) {
		problems.push_back(problem(spec, "the popup has no entry"));
		return;
	}
	const PopupEntry* start = spec.entry(spec.defaultValue.toInt());
	if (start == nullptr || start->isSeparator()) {
		problems.push_back(problem(spec, "the default names no entry"));
	}
}

void checkSpec(const ParamSpec& spec, std::vector<Error>& problems)
{
	if (spec.id < 1 || spec.id > kMaxDiskId) {
		problems.push_back(problem(spec, "the disk ID is not 1 to 9999"));
	} else if (isReservedParameterId(spec.id) && !spec.framework) {
		problems.push_back(problem(spec, "the disk IDs 9991 to 9999 belong to the framework"));
	}
	// After Effects draws the label of a button and a checkbox beside the name, which can then stay empty.
	if (spec.type != ParamType::TopicEnd && !(spec.name.empty() && !spec.label.empty())) {
		if (const Error name = checkName("the name", spec.name)) {
			problems.push_back(problem(spec, name.developerMessage()));
		}
	}
	if (!isFinite(spec.defaultValue)) {
		problems.push_back(problem(spec, "the default is not a finite number"));
	}
	if (spec.oldProjectValue && spec.type != ParamType::Arbitrary && !spec.accept(spec.oldProjectValue->value).ok()) {
		problems.push_back(problem(spec, "the value for old projects is not one the parameter takes"));
	}
	if (spec.hasControl() && (spec.controlWidth < 1 || spec.controlHeight < 1 || spec.controlWidth > kMostControlPixels || spec.controlHeight > kMostControlPixels)) {
		problems.push_back(problem(spec, "the control's size is not 1 to 4096 pixels"));
	}
	switch (spec.type) {
	case ParamType::FloatSlider:
		checkSlider(spec, problems);
		break;
	case ParamType::Popup:
		checkPopup(spec, problems);
		break;
	case ParamType::Color:
		if (const RGB* color = spec.defaultValue.tryAs<RGB>();
		    color == nullptr || std::min({color->r, color->g, color->b}) < 0 || std::max({color->r, color->g, color->b}) > 1) {
			problems.push_back(problem(spec, "the default color is not 0 to 1"));
		}
		break;
	default:
		break;
	}
}

}  // namespace

std::string popupLabel(std::string label)
{
	std::replace(label.begin(), label.end(), '|', '/');
	if (label.rfind("(-", 0) == 0) {
		label.insert(0, " ");
	}
	return label;
}

std::string_view toString(ParamType type) noexcept
{
	switch (type) {
	case ParamType::FloatSlider:
		return "FloatSlider";
	case ParamType::Angle:
		return "Angle";
	case ParamType::Checkbox:
		return "Checkbox";
	case ParamType::Popup:
		return "Popup";
	case ParamType::Color:
		return "Color";
	case ParamType::Point:
		return "Point";
	case ParamType::Point3D:
		return "Point3D";
	case ParamType::Layer:
		return "Layer";
	case ParamType::Path:
		return "Path";
	case ParamType::Arbitrary:
		return "Arbitrary";
	case ParamType::TopicStart:
		return "TopicStart";
	case ParamType::TopicEnd:
		return "TopicEnd";
	case ParamType::Button:
		return "Button";
	}
	return "Unknown";
}

// ---- ParamSpec --------------------------------------------------------------------------------------

bool ParamSpec::hasValue() const noexcept
{
	switch (type) {
	case ParamType::Layer:
	case ParamType::Path:
	case ParamType::TopicStart:
	case ParamType::TopicEnd:
	case ParamType::Button:
		return false;
	default:
		return true;
	}
}

int ParamSpec::entryIndex(std::string_view entryKey) const noexcept
{
	for (std::size_t i = 0; i < entries.size(); ++i) {
		if (!entries[i].isSeparator() && entries[i].key == entryKey) {
			return static_cast<int>(i) + 1;
		}
	}
	return 0;
}

const PopupEntry* ParamSpec::entry(int index) const noexcept
{
	return index < 1 || static_cast<std::size_t>(index) > entries.size() ? nullptr : &entries[static_cast<std::size_t>(index) - 1];
}

ParamValue ParamSpec::initialValue(Point2D layerSize) const
{
	const double x = layerSize.x / 100.0;
	const double y = layerSize.y / 100.0;
	if (type == ParamType::Arbitrary) {
		return {{}, arbitrary->make()};
	}
	if (const Point2D* point = defaultValue.tryAs<Point2D>()) {
		return {Value(Point2D{point->x * x, point->y * y}), nullptr};
	}
	// The depth is a percentage of the height.
	if (const Point3D* point = defaultValue.tryAs<Point3D>()) {
		return {Value(Point3D{point->x * x, point->y * y, point->z * y}), nullptr};
	}
	return {defaultValue, nullptr};
}

Result<Value> ParamSpec::accept(const Value& value) const
{
	const auto reject = [this](const char* why) { return problem(*this, why).with("type", std::string(toString(type))); };
	const bool number = value.is<double>() || value.is<int>() || value.is<bool>();
	if (!isFinite(value)) {
		return reject("the value is not finite");
	}
	switch (type) {
	case ParamType::FloatSlider: {
		if (!number) {
			break;
		}
		const double clamped = std::clamp(value.toDouble(), min, max);
		if (integer) {
			return Value(static_cast<int>(std::lround(clamped)));
		}
		return Value(clamped);
	}
	case ParamType::Angle:
		if (!number) {
			break;
		}
		return Value(value.toDouble());
	case ParamType::Checkbox:
		if (!number) {
			break;
		}
		return Value(value.toBool());
	case ParamType::Popup: {
		if (!number) {
			break;
		}
		const PopupEntry* chosen = entry(value.toInt());
		if (chosen == nullptr || chosen->isSeparator()) {
			return reject("no popup entry has this place");
		}
		return Value(value.toInt());
	}
	case ParamType::Color:
		if (const RGBA* color = value.tryAs<RGBA>()) {
			return Value(RGB{color->r, color->g, color->b});
		}
		if (!value.is<RGB>()) {
			break;
		}
		return value;
	case ParamType::Point:
		if (!value.is<Point2D>()) {
			break;
		}
		return value;
	case ParamType::Point3D:
		if (!value.is<Point3D>()) {
			break;
		}
		return value;
	default:
		return reject("the parameter holds no plain value");
	}
	return reject("the value is of another kind");
}

Result<Value> ParamSpec::acceptStored(const Value& value) const
{
	if (type == ParamType::Popup && isFinite(value) && (value.is<double>() || value.is<int>())) {
		const int place = value.toInt();
		if (const PopupEntry* chosen = entry(place); chosen == nullptr || chosen->isSeparator()) {
			if (isNewStrayPlace(*this, place)) {
				systemLog().warning("The parameter " + name + " has no entry " + std::to_string(place) + ". Its default entry stands in.");
			}
			return defaultValue;
		}
	}
	return accept(value);
}

// ---- ParamDeclarations ------------------------------------------------------------------------------

ParamSpec& ParamDeclarations::add(ParamType type, ParameterId id, std::string name)
{
	ParamSpec& spec = specs_.emplace_back();
	spec.type = type;
	spec.id = id;
	spec.name = std::move(name);
	spec.framework = framework_;
	return spec;
}

ParamBuilder<FloatSliderParam> ParamDeclarations::floatSlider(ParameterId id, std::string name)
{
	ParamSpec& spec = add(ParamType::FloatSlider, id, std::move(name));
	spec.defaultValue = Value(0.0);
	return ParamBuilder<FloatSliderParam>(spec);
}

ParamBuilder<IntegerSliderParam> ParamDeclarations::integerSlider(ParameterId id, std::string name)
{
	ParamSpec& spec = add(ParamType::FloatSlider, id, std::move(name));
	spec.defaultValue = Value(0);
	spec.integer = true;
	spec.precision = 0;
	return ParamBuilder<IntegerSliderParam>(spec);
}

ParamBuilder<AngleParam> ParamDeclarations::angle(ParameterId id, std::string name)
{
	ParamSpec& spec = add(ParamType::Angle, id, std::move(name));
	spec.defaultValue = Value(0.0);
	return ParamBuilder<AngleParam>(spec);
}

ParamBuilder<CheckboxParam> ParamDeclarations::checkbox(ParameterId id, std::string name)
{
	ParamSpec& spec = add(ParamType::Checkbox, id, std::move(name));
	spec.defaultValue = Value(false);
	return ParamBuilder<CheckboxParam>(spec);
}

ParamBuilder<PopupParam> ParamDeclarations::popup(ParameterId id, std::string name, std::vector<PopupEntry> entries)
{
	ParamSpec& spec = add(ParamType::Popup, id, std::move(name));
	spec.entries = std::move(entries);
	const auto first = std::find_if(spec.entries.begin(), spec.entries.end(), [](const PopupEntry& entry) { return !entry.isSeparator(); });
	spec.defaultValue = Value(static_cast<int>(first - spec.entries.begin()) + 1);
	return ParamBuilder<PopupParam>(spec);
}

ParamBuilder<ColorParam> ParamDeclarations::color(ParameterId id, std::string name)
{
	ParamSpec& spec = add(ParamType::Color, id, std::move(name));
	spec.defaultValue = Value(RGB{});
	return ParamBuilder<ColorParam>(spec);
}

ParamBuilder<PointParam> ParamDeclarations::point(ParameterId id, std::string name)
{
	ParamSpec& spec = add(ParamType::Point, id, std::move(name));
	spec.defaultValue = Value(Point2D{50, 50});
	return ParamBuilder<PointParam>(spec);
}

ParamBuilder<Point3DParam> ParamDeclarations::point3D(ParameterId id, std::string name)
{
	ParamSpec& spec = add(ParamType::Point3D, id, std::move(name));
	spec.defaultValue = Value(Point3D{50, 50, 0});
	spec.needs = Capability::Point3DParameter;
	return ParamBuilder<Point3DParam>(spec);
}

ParamBuilder<LayerParam> ParamDeclarations::layer(ParameterId id, std::string name)
{
	return ParamBuilder<LayerParam>(add(ParamType::Layer, id, std::move(name)));
}

ParamBuilder<PathParam> ParamDeclarations::path(ParameterId id, std::string name)
{
	return ParamBuilder<PathParam>(add(ParamType::Path, id, std::move(name)));
}

ParamBuilder<ButtonParam> ParamDeclarations::button(ParameterId id, std::string name)
{
	ParamSpec& spec = add(ParamType::Button, id, std::move(name));
	spec.label = spec.name;
	spec.notifies = true;
	spec.animates = false;
	spec.needs = Capability::ButtonParameter;
	return ParamBuilder<ButtonParam>(spec);
}

TopicParam ParamDeclarations::topic(ParameterId startId, ParameterId endId, std::string name, const std::function<void()>& contents, bool collapsed)
{
	ParamSpec& start = add(ParamType::TopicStart, startId, std::move(name));
	start.collapsed = collapsed;
	if (contents) {
		contents();
	}
	add(ParamType::TopicEnd, endId, {});
	return TopicParam{startId};
}

// ---- ParamTable -------------------------------------------------------------------------------------

ParamTable ParamTable::build(ParamDeclarations declarations, std::vector<Error>& problems)
{
	ParamTable table;
	table.specs_ = std::move(declarations.specs_);
	const std::set<ParameterId> retired(declarations.retired_.begin(), declarations.retired_.end());
	for (const ParamSpec& spec : table.specs_) {
		checkSpec(spec, problems);
		if (retired.count(spec.id) != 0) {
			problems.push_back(problem(spec, "the disk ID is retired"));
		}
		const auto [other, isNew] = table.byId_.emplace(spec.id, &spec);
		if (!isNew) {
			problems.push_back(problem(spec, "the disk ID is used twice").with("other", other->second->name));
		}
		if (!spec.key.empty() && !table.byKey_.emplace(spec.key, &spec).second) {
			problems.push_back(problem(spec, "the key " + spec.key + " is used twice"));
		}
	}
	return table;
}

const ParamSpec* ParamTable::find(ParameterId id) const noexcept
{
	const auto found = byId_.find(id);
	return found == byId_.end() ? nullptr : found->second;
}

const ParamSpec* ParamTable::findKey(std::string_view key) const noexcept
{
	const auto found = byKey_.find(key);
	return found == byKey_.end() ? nullptr : found->second;
}

OFXGRIP_AEGRIP_NAMESPACE_END
