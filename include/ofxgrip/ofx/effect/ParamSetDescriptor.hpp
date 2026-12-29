// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamSetDescriptor.hpp
	@brief Declares the parameters of one context, with a builder per OpenFX type.

	Introduced in OfxGrip 0.5.0. An `add` call returns a builder, and the builder converts to the
	parameter's typed handle:

	@code
	radius_ = context.params().addDouble("radius").label("Radius").range(0, 100);
	@endcode

	The descriptor keeps its first error, and the describe action fails with it.
*/
#pragma once

#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <deque>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class ParamSetDescriptor;

namespace detail {

template <typename T>
std::vector<double> paramNumbers(const T& value)
{
	if constexpr (std::is_same_v<T, Point2D> || std::is_same_v<T, Integer2D>) {
		return {static_cast<double>(value.x), static_cast<double>(value.y)};
	} else if constexpr (std::is_same_v<T, Point3D> || std::is_same_v<T, Integer3D>) {
		return {static_cast<double>(value.x), static_cast<double>(value.y), static_cast<double>(value.z)};
	} else if constexpr (std::is_same_v<T, RGB>) {
		return {value.r, value.g, value.b};
	} else if constexpr (std::is_same_v<T, RGBA>) {
		return {value.r, value.g, value.b, value.a};
	} else {
		return {static_cast<double>(value)};
	}
}

}  // namespace detail

/*! The settings every type has. */
template <typename Self, typename Handle>
class ParamBuilder {
public:
	ParamBuilder(ParamSetDescriptor& set, ParamDeclaration& declaration) : set_(&set), declaration_(&declaration) {}

	/*! Declares the identifier. Without the call the framework assigns one. The call comes before
	    the builder converts to a handle. */
	Self& id(ParameterId value);
	Self& label(std::string text) { declaration_->label = std::move(text); return self(); }
	Self& hint(std::string text) { declaration_->hint = std::move(text); return self(); }
	Self& scriptName(std::string text) { declaration_->scriptName = std::move(text); return self(); }
	Self& parent(const GroupParam& group) { declaration_->parent = group.name; return self(); }
	Self& secret(bool on = true) { declaration_->secret = on; return self(); }
	Self& enabled(bool on) { declaration_->enabled = on; return self(); }
	/*! A host that cannot animate the type overrides `true`. */
	Self& animates(bool on) { declaration_->animates = on; return self(); }
	Self& persistent(bool on) { declaration_->persistent = on; return self(); }
	Self& evaluateOnChange(bool on) { declaration_->evaluateOnChange = on; return self(); }
	Self& canUndo(bool on) { declaration_->canUndo = on; return self(); }
	/*! A property of one host. The modules under `ext/` make them. */
	Self& extension(ExtensionProperty property) { declaration_->extensionProperties.push_back(std::move(property)); return self(); }
	Self& cacheInvalidation(CacheInvalidation value) { declaration_->invalidation = value; return self(); }

	Handle handle() const;
	operator Handle() const { return handle(); }  // NOLINT(google-explicit-constructor)
	const ParamDeclaration& declaration() const noexcept { return *declaration_; }

protected:
	Self& self() noexcept { return static_cast<Self&>(*this); }
	ParamSetDescriptor* set_;
	ParamDeclaration* declaration_;
};

/*! Doubles, integers, and colors. */
template <typename T>
class NumericBuilder final : public ParamBuilder<NumericBuilder<T>, ParamOf<T>> {
	using Base = ParamBuilder<NumericBuilder<T>, ParamOf<T>>;
	static constexpr bool kDouble = std::is_same_v<T, double> || std::is_same_v<T, Point2D> || std::is_same_v<T, Point3D>;

public:
	using Base::Base;
	NumericBuilder& defaultValue(const T& value) { this->declaration_->defaultValue = detail::paramValue(value); return *this; }
	NumericBuilder& range(const T& low, const T& high)
	{
		this->declaration_->minimum = detail::paramNumbers(low);
		this->declaration_->maximum = detail::paramNumbers(high);
		return *this;
	}
	NumericBuilder& displayRange(const T& low, const T& high)
	{
		this->declaration_->displayMinimum = detail::paramNumbers(low);
		this->declaration_->displayMaximum = detail::paramNumbers(high);
		return *this;
	}
	NumericBuilder& dimensionLabels(std::vector<std::string> labels) { this->declaration_->dimensionLabels = std::move(labels); return *this; }
	NumericBuilder& increment(double value) requires(kDouble) { this->declaration_->increment = value; return *this; }
	NumericBuilder& digits(int value) requires(kDouble) { this->declaration_->digits = value; return *this; }
	NumericBuilder& doubleType(DoubleType value) requires(kDouble) { this->declaration_->doubleType = value; return *this; }
	/*! `Normalised` states the default as a fraction of the project. Where the host lacks the
	    property (Q-RESOLVE-005) the framework converts the default when an instance is first
	    created. */
	NumericBuilder& defaultCoordinates(CoordinateSystem value) requires(kDouble) { this->declaration_->defaultCoordinates = value; return *this; }
	/*! Marks a time parameter on the host's timeline. */
	NumericBuilder& timeMarker(bool on = true) requires(kDouble) { this->declaration_->timeMarker = on; return *this; }
};

class BooleanBuilder final : public ParamBuilder<BooleanBuilder, BooleanParam> {
public:
	using ParamBuilder::ParamBuilder;
	BooleanBuilder& defaultValue(bool value) { declaration_->defaultValue = Value(value); return *this; }
};

class ChoiceBuilder final : public ParamBuilder<ChoiceBuilder, ChoiceParam> {
public:
	using ParamBuilder::ParamBuilder;
	/*! Adds an entry. A project saves the index, so a new entry goes at the end; `order` places it
	    elsewhere in the menu on a host with OpenFX 1.5's choice order. */
	ChoiceBuilder& option(std::string label, std::optional<int> order = std::nullopt) { declaration_->options.push_back({std::move(label), {}, order}); return *this; }
	ChoiceBuilder& defaultIndex(int index) { declaration_->defaultValue = Value(index); return *this; }
};

class StrChoiceBuilder final : public ParamBuilder<StrChoiceBuilder, StringParam> {
public:
	using ParamBuilder::ParamBuilder;
	/*! Adds an entry. A project saves `value`. */
	StrChoiceBuilder& option(std::string value, std::string label, std::optional<int> order = std::nullopt) { declaration_->options.push_back({std::move(label), std::move(value), order}); return *this; }
	StrChoiceBuilder& defaultValue(std::string value) { declaration_->defaultValue = Value(std::move(value)); return *this; }
};

class StringBuilder final : public ParamBuilder<StringBuilder, StringParam> {
public:
	using ParamBuilder::ParamBuilder;
	StringBuilder& defaultValue(std::string value) { declaration_->defaultValue = Value(std::move(value)); return *this; }
	StringBuilder& mode(StringMode value) { declaration_->stringMode = value; return *this; }
	/*! Whether a file or folder path names something that exists. The default is true. */
	StringBuilder& filePathExists(bool on) { declaration_->filePathExists = on; return *this; }
};

class BytesBuilder final : public ParamBuilder<BytesBuilder, BytesParam> {
public:
	using ParamBuilder::ParamBuilder;
	BytesBuilder& defaultValue(Bytes value) { declaration_->defaultValue = Value(std::move(value)); return *this; }
};

/*! A custom parameter holds text the effect defines. When it animates, the host asks
    `ImageEffect::interpolateCustom` for the text between two keys. */
class CustomBuilder final : public ParamBuilder<CustomBuilder, StringParam> {
public:
	using ParamBuilder::ParamBuilder;
	CustomBuilder& defaultValue(std::string value) { declaration_->defaultValue = Value(std::move(value)); return *this; }
};

/*! A custom parameter that holds a path. The framework moves the points between two keyframes. Introduced
    in OfxGrip 0.5.0. */
class PathBuilder final : public ParamBuilder<PathBuilder, PathParam> {
public:
	using ParamBuilder::ParamBuilder;
	PathBuilder& defaultValue(const PathData& value) { declaration_->defaultValue = detail::paramValue(value); return *this; }
};

class ParametricBuilder final : public ParamBuilder<ParametricBuilder, ParametricParam> {
public:
	using ParamBuilder::ParamBuilder;
	ParametricBuilder& curves(int count) { declaration_->curves = count; return *this; }
	ParametricBuilder& curveLabels(std::vector<std::string> labels) { declaration_->dimensionLabels = std::move(labels); return *this; }
	ParametricBuilder& curveColours(std::vector<RGB> colours) { declaration_->curveColours = std::move(colours); return *this; }
	ParametricBuilder& range(double low, double high) { declaration_->curveRange = {low, high}; return *this; }
	/*! Adds a default control point. A curve without one is the identity. */
	ParametricBuilder& point(int curve, double position, double value);
	/*! The samples of each curve a snapshot carries, 2 or more. A render reads between them in a
	    straight line. The default is 256. */
	ParametricBuilder& samples(int count) { declaration_->curveSamples = count; return *this; }
};

class ButtonBuilder final : public ParamBuilder<ButtonBuilder, ButtonParam> {
public:
	using ParamBuilder::ParamBuilder;
};

class GroupBuilder final : public ParamBuilder<GroupBuilder, GroupParam> {
public:
	using ParamBuilder::ParamBuilder;
	GroupBuilder& open(bool on) { declaration_->open = on; return *this; }
};

class PageBuilder final : public ParamBuilder<PageBuilder, PageParam> {
public:
	using ParamBuilder::ParamBuilder;
	PageBuilder& child(const ParamHandle& param) { declaration_->children.push_back(param.name); return *this; }
	PageBuilder& skipRow();
	PageBuilder& skipColumn();
};

class ParamSetDescriptor {
public:
	explicit ParamSetDescriptor(ParameterIds& ids) : ids_(ids) {}
	ParamSetDescriptor(const ParamSetDescriptor&) = delete;
	ParamSetDescriptor& operator=(const ParamSetDescriptor&) = delete;

	/*! Each call declares one parameter. A project saves it under `name`, so the name does not
	    change between versions of the effect. */
	NumericBuilder<double> addDouble(std::string name) { return {*this, add(std::move(name), ParamType::Double)}; }
	/*! A part of a whole, from 0 to 1. A host that knows scales shows 1 as 100 percent. Introduced in
	    OfxGrip 0.5.0. */
	NumericBuilder<double> addPercent(std::string name) { return addDouble(std::move(name)).doubleType(DoubleType::Scale).range(0, 1).displayRange(0, 1).increment(0.01).digits(3); }
	NumericBuilder<Point2D> addDouble2D(std::string name) { return {*this, add(std::move(name), ParamType::Double2D)}; }
	NumericBuilder<Point3D> addDouble3D(std::string name) { return {*this, add(std::move(name), ParamType::Double3D)}; }
	NumericBuilder<int> addInteger(std::string name) { return {*this, add(std::move(name), ParamType::Integer)}; }
	/*! Stored as a Double2D, or a Double3D, on a host that fails on integer vectors
	    (Q-RESOLVE-012). The values stay whole numbers. */
	NumericBuilder<Integer2D> addInteger2D(std::string name) { return {*this, add(std::move(name), ParamType::Integer2D)}; }
	NumericBuilder<Integer3D> addInteger3D(std::string name) { return {*this, add(std::move(name), ParamType::Integer3D)}; }
	NumericBuilder<RGB> addRGB(std::string name) { return {*this, add(std::move(name), ParamType::RGB)}; }
	NumericBuilder<RGBA> addRGBA(std::string name) { return {*this, add(std::move(name), ParamType::RGBA)}; }
	BooleanBuilder addBoolean(std::string name) { return {*this, add(std::move(name), ParamType::Boolean)}; }
	ChoiceBuilder addChoice(std::string name) { return {*this, add(std::move(name), ParamType::Choice)}; }
	/*! `StrChoice`, `Bytes`, and `Parametric` depend on the host. `ContextDescriptor::supports`
	    tells. Where the host lacks the type, the parameter is left out and reads as its default. */
	StrChoiceBuilder addStrChoice(std::string name) { return {*this, add(std::move(name), ParamType::StrChoice)}; }
	StringBuilder addString(std::string name) { return {*this, add(std::move(name), ParamType::String)}; }
	BytesBuilder addBytes(std::string name) { return {*this, add(std::move(name), ParamType::Blob)}; }
	CustomBuilder addCustom(std::string name) { return {*this, add(std::move(name), ParamType::Custom)}; }
	/*! A path the user draws in the viewer with `PathPart`. Introduced in OfxGrip 0.5.0. */
	PathBuilder addPath(std::string name) { return {*this, add(std::move(name), ParamType::Custom)}; }
	ParametricBuilder addParametric(std::string name) { return {*this, add(std::move(name), ParamType::Parametric)}; }
	ButtonBuilder addPushButton(std::string name) { return {*this, add(std::move(name), ParamType::PushButton)}; }
	GroupBuilder addGroup(std::string name) { return {*this, add(std::move(name), ParamType::Group)}; }
	/*! Without a page of its own, an effect gets one with every top-level parameter where the host
	    uses pages. */
	PageBuilder addPage(std::string name) { return {*this, add(std::move(name), ParamType::Page)}; }

	/*! The declarations in order. */
	const std::deque<ParamDeclaration>& declarations() const noexcept { return declarations_; }
	const ParamDeclaration* find(std::string_view name) const noexcept;
	/*! Gives every parameter its identifier and checks the declarations. */
	Error finish();

	void declareId(ParamDeclaration& declaration, ParameterId id);
	ParameterId resolveId(ParamDeclaration& declaration);
	/*! Keeps the first error. */
	void fail(Error error);

private:
	friend class ContextDescriptor;
	friend class FrameworkParams;
	ParamDeclaration& add(std::string name, ParamType type);
	/*! `add` without the rules for an author's names. */
	ParamDeclaration& declare(std::string name, ParamType type);
	ParamDeclaration& reject(const std::string& name, ParamType type, const char* message);
	Error check(const ParamDeclaration& declaration) const;
	ParameterIds& ids_;
	std::deque<ParamDeclaration> declarations_;
	/*! The declarations that failed. A builder may still write to one. */
	std::deque<ParamDeclaration> rejected_;
	Error error_;
};

template <typename Self, typename Handle>
Self& ParamBuilder<Self, Handle>::id(ParameterId value)
{
	set_->declareId(*declaration_, value);
	return self();
}

template <typename Self, typename Handle>
Handle ParamBuilder<Self, Handle>::handle() const
{
	Handle out;
	out.name = declaration_->name;
	out.id = set_->resolveId(*declaration_);
	return out;
}

OFXGRIP_NAMESPACE_END
