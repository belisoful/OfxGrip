// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ParameterMap.hpp"

#include <ofxgrip/adapters/aegrip/ValueControls.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <cmath>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! A menu has no separators in OpenFX, so an entry's index counts only the entries a user can choose. */
int choiceIndexOf(const ParamSpec& spec, int place) noexcept
{
	int index = 0;
	for (int i = 1; i < place; ++i) {
		const PopupEntry* entry = spec.entry(i);
		index += entry != nullptr && !entry->isSeparator() ? 1 : 0;
	}
	return index;
}

int placeOf(const ParamSpec& spec, int choiceIndex) noexcept
{
	int index = -1;
	for (std::size_t i = 0; i < spec.entries.size(); ++i) {
		index += spec.entries[i].isSeparator() ? 0 : 1;
		if (index == choiceIndex) {
			return static_cast<int>(i) + 1;
		}
	}
	return 0;
}

/*! An angle in the other direction. An effect's degrees turn clockwise, and an OpenFX host's turn
    counterclockwise. */
double turned(double degrees) noexcept
{
	return degrees == 0 ? 0.0 : -degrees;
}

}  // namespace

ParameterId ParameterMap::nativeId(ParameterId id) const noexcept
{
	const auto found = ids_.find(id);
	return found == ids_.end() ? kParameterIdNone : found->second;
}

const ParamSpec* ParameterMap::find(std::string_view name) const noexcept
{
	const auto found = byName_.find(name);
	return found == byName_.end() ? nullptr : found->second;
}

const BooleanParam* ParameterMap::panelSwitch(ParameterId id) const noexcept
{
	const auto found = switches_.find(id);
	return found == switches_.end() ? nullptr : &found->second;
}

std::string ParameterMap::textOf(const ParamSpec& spec, const void* value)
{
	return spec.isText() ? spec.arbitrary->toText(value).value_or(std::string()) : base64Encode(spec.arbitrary->flatten(value));
}

std::shared_ptr<const void> ParameterMap::arbitraryOf(const ParamSpec& spec, std::string_view text)
{
	if (spec.isText()) {
		return spec.arbitrary->fromText(text);
	}
	Bytes bytes;
	if (!base64Decode(text, bytes)) {
		return nullptr;
	}
	Result<std::shared_ptr<void>> value = spec.arbitrary->unflatten(bytes);
	return value.ok() ? value.value() : nullptr;
}

Value ParameterMap::toHost(const ParamSpec& spec, const ParamValue& value, const LayerGrid& grid)
{
	switch (spec.type) {
	case ParamType::Popup:
		return Value(choiceIndexOf(spec, value.value.as<int>()));
	case ParamType::Angle:
		return Value(turned(value.value.toDouble()));
	case ParamType::Point:
		return Value(grid.toCanonical(value.value.as<Point2D>()));
	case ParamType::Point3D: {
		const Point3D& point = value.value.as<Point3D>();
		const double x = 100.0 / std::max(1, grid.width());
		const double y = 100.0 / std::max(1, grid.height());
		return Value(Point3D{point.x * x, point.y * y, point.z * y});
	}
	case ParamType::Arbitrary:
		return Value(textOf(spec, value.arbitrary.get()));
	default:
		return value.value;
	}
}

ParamValue ParameterMap::fromHost(const ParamSpec& spec, const Value& value, const LayerGrid& grid)
{
	switch (spec.type) {
	case ParamType::Popup: {
		return {Value(placeOf(spec, value.is<int>() ? value.as<int>() : 0)), nullptr};
	}
	case ParamType::Angle: {
		const double* degrees = value.tryAs<double>();
		return {degrees != nullptr ? Value(turned(*degrees)) : value, nullptr};
	}
	case ParamType::Point: {
		const Point2D* point = value.tryAs<Point2D>();
		return {point != nullptr ? Value(grid.fromCanonical(*point)) : value, nullptr};
	}
	case ParamType::Point3D: {
		const Point3D* point = value.tryAs<Point3D>();
		return {point != nullptr ? Value(Point3D{point->x * grid.width() / 100, point->y * grid.height() / 100, point->z * grid.height() / 100}) : value, nullptr};
	}
	case ParamType::Arbitrary: {
		const std::string* text = value.tryAs<std::string>();
		return {{}, text != nullptr ? arbitraryOf(spec, *text) : nullptr};
	}
	default:
		return {value, nullptr};
	}
}

PathData ParameterMap::pathFromHost(const Value& value, const LayerGrid& grid)
{
	const std::string* text = value.tryAs<std::string>();
	PathData path;
	if (text == nullptr || PathData::fromText(*text, path)) {
		return {};
	}
	std::vector<PathVertex> vertices = path.vertices();
	for (PathVertex& vertex : vertices) {
		const Point2D at = grid.fromCanonical(vertex.location);
		const auto turnedOver = [&](const Point2D& tangent) {
			const Point2D end = grid.fromCanonical(Point2D{vertex.location.x + tangent.x, vertex.location.y + tangent.y});
			return Point2D{end.x - at.x, end.y - at.y};
		};
		vertex.inTangent = turnedOver(vertex.inTangent);
		vertex.outTangent = turnedOver(vertex.outTangent);
		vertex.location = at;
	}
	return PathData(std::move(vertices), path.closed());
}

void ParameterMap::declare(ContextDescriptor& context)
{
	const HostProfile profile(context.host());
	std::vector<GroupParam> topics{{}};
	for (const ParamSpec& spec : declaration_.params().specs()) {
		if (!spec.isOfferedBy(profile)) {
			continue;
		}
		if (spec.type == ParamType::TopicEnd) {
			topics.pop_back();
			continue;
		}
		if (spec.type == ParamType::TopicStart) {
			const std::string name = nameOf(spec.id);
			topics.push_back(context.params().addGroup(name).label(spec.name).open(!spec.collapsed).secret(spec.hidden).parent(topics.back()));
			ids_[spec.id] = topics.back().id;
			byName_[name] = &spec;
			continue;
		}
		declare(context, spec, topics.back());
	}
	if (declaration_.descriptor().optionsDialog) {
		options_ = context.params().addPushButton("options").label(declaration_.descriptor().optionsName.empty() ? "Options..." : declaration_.descriptor().optionsName);
	}
}

void ParameterMap::declare(ContextDescriptor& context, const ParamSpec& spec, const GroupParam& parent)
{
	ParamSetDescriptor& params = context.params();
	const std::string name = nameOf(spec.id);
	const auto keep = [&](auto builder) {
		// The Fusion page gives a custom parameter a row without a control.
		builder.label(spec.shownName()).parent(parent).secret(spec.hidden || spec.type == ParamType::Path || (spec.type == ParamType::Arbitrary && !spec.isText()));
		if (spec.hasValue()) {
			builder.animates(spec.animates);
		}
		// The framework's own parameters use identifiers that OfxGrip reserves too.
		if (!isReservedParameterId(spec.id)) {
			builder.id(spec.id);
		}
		ids_[spec.id] = builder.handle().id;
		byName_[name] = &spec;
	};
	switch (spec.type) {
	case ParamType::FloatSlider:
		if (spec.integer) {
			const auto whole = [](double v) { return static_cast<int>(std::lround(v)); };
			keep(params.addInteger(name).range(whole(spec.min), whole(spec.max)).displayRange(whole(spec.sliderMin), whole(spec.sliderMax)).defaultValue(whole(spec.defaultValue.toDouble())));
		} else {
			keep(params.addDouble(name).range(spec.min, spec.max).displayRange(spec.sliderMin, spec.sliderMax).digits(spec.precision).defaultValue(spec.defaultValue.toDouble()));
		}
		break;
	case ParamType::Angle:
		keep(params.addDouble(name).doubleType(DoubleType::Angle).defaultValue(turned(spec.defaultValue.toDouble())));
		break;
	case ParamType::Checkbox:
		keep(params.addBoolean(name).hint(spec.name.empty() ? std::string() : spec.label).defaultValue(spec.defaultValue.as<bool>()));
		break;
	case ParamType::Popup: {
		ChoiceBuilder choice = params.addChoice(name);
		for (const PopupEntry& entry : spec.entries) {
			if (!entry.isSeparator()) {
				choice.option(entry.label);
			}
		}
		choice.defaultIndex(choiceIndexOf(spec, spec.defaultValue.as<int>()));
		if (spec.actions) {
			choice.evaluateOnChange(false).canUndo(false).persistent(false);
		}
		keep(choice);
		break;
	}
	case ParamType::Color:
		keep(params.addRGB(name).defaultValue(spec.defaultValue.as<RGB>()));
		break;
	case ParamType::Point: {
		const Point2D& percent = spec.defaultValue.as<Point2D>();
		keep(params.addDouble2D(name).doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({percent.x / 100, 1 - percent.y / 100}));
		break;
	}
	case ParamType::Point3D:
		keep(params.addDouble3D(name).hint("Percentages of the layer's size, from its top left corner").defaultValue(spec.defaultValue.as<Point3D>()));
		break;
	case ParamType::Layer:
		context.addClip(name).label(spec.name).optional().temporalAccess(declaration_.descriptor().readsOtherTimes);
		byName_[name] = &spec;
		break;
	case ParamType::Arbitrary:
		if (spec.isText()) {
			const std::string text = textOf(spec, spec.arbitrary->make().get());
			const bool lines = spec.multiline || spec.controlHeight >= 2 * kTextRow.height || text.find('\n') != std::string::npos;
			keep(params.addString(name).mode(lines ? StringMode::MultiLine : StringMode::SingleLine).defaultValue(text));
			break;
		}
		keep(params.addCustom(name).defaultValue(textOf(spec, spec.arbitrary->make().get())));
		break;
	case ParamType::Button:
		keep(params.addPushButton(name).hint(spec.name.empty() ? std::string() : spec.label));
		break;
	case ParamType::Path:
		keep(params.addPath(name));
		if (HostProfile(context.host()).supports(Capability::CustomUI)) {
			switches_[spec.id] = params.addBoolean(name + "control").label(pathSwitchLabel(spec.shownName())).hint("Draws the path over the image. A press adds a corner, and a press on the first corner closes the path.").parent(parent).animates(false).evaluateOnChange(false).defaultValue(false).secret(spec.hidden);
		}
		return;
	case ParamType::TopicStart:
	case ParamType::TopicEnd:
		break;
	}
	if (spec.hasControl() && !spec.isText() && HostProfile(context.host()).supports(Capability::CustomUI)) {
		switches_[spec.id] = params.addBoolean(name + "control").label(controlSwitchLabel(spec.shownName())).hint("Shows the control over the image").parent(parent).animates(false).evaluateOnChange(false).defaultValue(false).secret(spec.hidden);
	}
}

OFXGRIP_AEGRIP_NAMESPACE_END
