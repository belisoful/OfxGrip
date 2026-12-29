// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamDeclaration.hpp
	@brief A native effect's parameters as the effect declares them: every OpenFX type, the typed
	       handles that name a parameter, and the identifiers behind them.

	Introduced in OfxGrip 0.5.0. A project saves a parameter under its name. The snapshot, the
	overlays, and the kernel tools use a `ParameterId`, so every handle carries both.
*/
#pragma once

#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/ofx/effect/ExtensionProperty.hpp>
#include <ofxgrip/ofx/effect/RenderSnapshot.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The OpenFX parameter types, under their OpenFX names. */
enum class ParamType : std::uint8_t {
	Double = 0,
	Double2D,
	Double3D,
	Integer,
	Integer2D,
	Integer3D,
	RGB,
	RGBA,
	Boolean,
	Choice,
	StrChoice,
	String,
	Blob,        /*!< `OfxParamTypeBytes`. Named as `ValueKind::Blob` is, because GCC's -Wshadow objects to `Bytes`. */
	Custom,
	Parametric,
	PushButton,
	Group,
	Page,
};

/*! The OpenFX name of a type. */
const char* ofxParamTypeName(ParamType type) noexcept;
/*! The numbers one value holds, 1 to 4, or 0 for a type that holds text, bytes, or nothing. */
int paramDimensions(ParamType type) noexcept;
/*! Whether the type's numbers are integers. A boolean and a choice are. */
bool paramIsInteger(ParamType type) noexcept;
/*! Whether a parameter of the type has a value of its own. A curve, a button, a group, and a page
    have none. */
bool paramHasValue(ParamType type) noexcept;

/*! What a double measures. The host picks its control and its unit from it. */
enum class DoubleType : std::uint8_t {
	Plain = 0,
	Scale,
	Angle,
	RelativeTime,  /*!< `kOfxParamDoubleTypeTime`: from the start of the effect. */
	AbsoluteTime,
	X,
	Y,
	XY,
	XAbsolute,
	YAbsolute,
	XYAbsolute,
};
const char* ofxDoubleTypeName(DoubleType type) noexcept;

enum class CoordinateSystem : std::uint8_t {
	Canonical = 0,
	Normalised,  /*!< Fractions of the project size. */
	HostDefault, /*!< Not stated to the host. Nuke then reads a position as `Normalised` (Q-NUKE-013). */
};

enum class StringMode : std::uint8_t {
	SingleLine = 0,
	MultiLine,
	FilePath,
	DirectoryPath,
	Label,
	RichText,
};
const char* ofxStringModeName(StringMode mode) noexcept;

/*! The frames a host drops from its cache when a parameter changes. */
enum class CacheInvalidation : std::uint8_t {
	ValueChange = 0,
	ValueChangeToEnd,
	All,
};
const char* ofxCacheInvalidationName(CacheInvalidation invalidation) noexcept;

/*! One entry of a choice. `value` is what a `StrChoice` saves. A `Choice` saves the entry's index,
    and `value` is empty. */
struct ChoiceEntry {
	std::string label;
	std::string value;
	std::optional<int> order;  /*!< The place in the menu, when it differs from the index. */
	bool operator==(const ChoiceEntry&) const = default;
};

/*! A pair or a triple of integers. A `Value` holds one as a `Point2D` or a `Point3D`. */
struct Integer2D {
	int x{0};
	int y{0};
	bool operator==(const Integer2D&) const = default;
};
struct Integer3D {
	int x{0};
	int y{0};
	int z{0};
	bool operator==(const Integer3D&) const = default;
};

/*! Everything an effect declares about one parameter. The builders of `ParamSetDescriptor` fill
    it. A field that does not apply to the type is ignored. */
struct ParamDeclaration {
	std::string name;
	ParamType type{ParamType::Double};
	ParameterId id{kParameterIdNone};
	std::string label;        /*!< Empty uses the name. */
	std::string hint;
	std::string scriptName;   /*!< Empty uses the name. */
	std::string parent;       /*!< A group's name, or empty. */
	bool secret{false};
	bool enabled{true};
	std::optional<bool> animates;  /*!< Unset follows the type and the host. */
	bool persistent{true};
	bool evaluateOnChange{true};
	bool canUndo{true};
	CacheInvalidation invalidation{CacheInvalidation::ValueChange};

	Value defaultValue;       /*!< Empty is zero, black, or no text. */
	std::vector<double> minimum;         /*!< One per dimension. Empty is unbounded. */
	std::vector<double> maximum;
	std::vector<double> displayMinimum;  /*!< Empty uses the hard range, or a range for the type. */
	std::vector<double> displayMaximum;
	std::optional<double> increment;
	std::optional<int> digits;
	DoubleType doubleType{DoubleType::Plain};
	CoordinateSystem defaultCoordinates{CoordinateSystem::Canonical};
	std::vector<std::string> dimensionLabels;
	bool timeMarker{false};

	std::vector<ChoiceEntry> options;
	StringMode stringMode{StringMode::SingleLine};
	bool filePathExists{true};
	bool open{true};                     /*!< A group's initial state. */
	std::vector<std::string> children;   /*!< A page's parameters, in order. */

	int curves{1};
	Point2D curveRange{0, 1};
	std::vector<RGB> curveColours;
	std::vector<std::vector<Point2D>> curvePoints;  /*!< Default control points, per curve. */
	int curveSamples{256};               /*!< The samples of each curve in the snapshot. */
	/*! The host defines and sets the parameter (`ContextDescriptor::contextParameter`). */
	bool hostControlled{false};
	std::vector<ExtensionProperty> extensionProperties;
	bool operator==(const ParamDeclaration&) const = default;
};

/*! The first identifier the framework assigns to a parameter that declares none. */
inline constexpr ParameterId kParameterIdAssignedFirst = 0x80000000u;

/*! The identifier of each parameter name of one plug-in, the same in every context and instance.
    @discussion A declared ID is kept. A name without one gets the next ID from
    `kParameterIdAssignedFirst` on. An assigned ID holds for the life of the process, so it is
    never written to a project or a file. Safe on any thread. */
class ParameterIds {
public:
	/*! Records a declared ID. Fails for an ID in the assigned range or in the framework's reserved
	    range, for 0, for an ID another name has, and for a second ID for one name. */
	Error declare(const std::string& name, ParameterId id);
	/*! The ID of a name, assigned on the first call. */
	ParameterId resolve(const std::string& name);

private:
	friend class FrameworkParams;
	Error record(const std::string& name, ParameterId id);
	std::mutex mutex_;
	std::map<std::string, ParameterId> byName_;
	std::map<ParameterId, std::string> byId_;
	ParameterId next_{kParameterIdAssignedFirst};
};

namespace detail {

/*! The numbers a value holds, one per dimension. Empty for text, bytes, and an empty value. */
std::vector<double> valueNumbers(const Value& value);

template <typename T>
Value paramValue(const T& value)
{
	return Value(value);
}
template <>
Value paramValue<Integer2D>(const Integer2D& value);
template <>
Value paramValue<Integer3D>(const Integer3D& value);
template <>
Value paramValue<PathData>(const PathData& value);

/*! The value as `T`, or `fallback` for a value of another kind. */
template <typename T>
T paramValueAs(const Value& value, const T& fallback)
{
	const T* v = value.tryAs<T>();
	return v != nullptr ? *v : fallback;
}
template <>
double paramValueAs<double>(const Value& value, const double& fallback);
template <>
int paramValueAs<int>(const Value& value, const int& fallback);
template <>
bool paramValueAs<bool>(const Value& value, const bool& fallback);
template <>
Integer2D paramValueAs<Integer2D>(const Value& value, const Integer2D& fallback);
template <>
Integer3D paramValueAs<Integer3D>(const Value& value, const Integer3D& fallback);
template <>
PathData paramValueAs<PathData>(const Value& value, const PathData& fallback);

}  // namespace detail

/*! Names one parameter. */
struct ParamHandle {
	std::string name;
	ParameterId id{kParameterIdNone};
	explicit operator bool() const noexcept { return id != kParameterIdNone; }
};

/*! Names a parameter whose value is a `T`: `double`, `Point2D`, `Point3D`, `int`, `Integer2D`,
    `Integer3D`, `RGB`, `RGBA`, `bool`, `std::string`, `Bytes`, or `PathData`. A choice is an `int`, its index. */
template <typename T>
struct ParamOf : ParamHandle {
	/*! The value a render reads. */
	T in(const RenderSnapshot& snapshot, const T& fallback = {}) const
	{
		const Value* value = snapshot.value(id);
		return value != nullptr ? detail::paramValueAs<T>(*value, fallback) : fallback;
	}
};

using DoubleParam = ParamOf<double>;
using Double2DParam = ParamOf<Point2D>;
using Double3DParam = ParamOf<Point3D>;
using IntegerParam = ParamOf<int>;
using Integer2DParam = ParamOf<Integer2D>;
using Integer3DParam = ParamOf<Integer3D>;
using RGBParam = ParamOf<RGB>;
using RGBAParam = ParamOf<RGBA>;
using BooleanParam = ParamOf<bool>;
using ChoiceParam = ParamOf<int>;
using StringParam = ParamOf<std::string>;
using BytesParam = ParamOf<Bytes>;
/*! A path in a custom parameter, as `PathPart` edits it. Introduced in OfxGrip 0.5.0. */
using PathParam = ParamOf<PathData>;

/*! Names a parametric parameter. */
struct ParametricParam : ParamHandle {
	/*! A curve's value at a position, from the samples in the snapshot. A snapshot without them
	    gives `position`, which is OpenFX's default curve. */
	double in(const RenderSnapshot& snapshot, int curve, double position) const;
};

struct ButtonParam : ParamHandle {};
struct GroupParam : ParamHandle {};
struct PageParam : ParamHandle {};

/*! The key of a parametric parameter's samples in the snapshot's extras. */
std::string curveSamplesKey(std::string_view name);
/*! Encodes `curves` tables of equal length over `range`. */
Bytes encodeCurveSamples(Point2D range, const std::vector<std::vector<double>>& curves);
/*! A curve's value at a position, or nothing when the bytes do not hold the curve. A position
    outside the range takes the nearest end. */
std::optional<double> curveSampleAt(const Bytes& samples, int curve, double position);

OFXGRIP_NAMESPACE_END
