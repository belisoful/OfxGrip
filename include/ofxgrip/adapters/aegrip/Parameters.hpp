// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Parameters.hpp
	@brief The parameters of an effect: their declaration, their typed handles, and the table that maps
	       a disk ID to the host's index.

	Introduced in OfxGrip 0.5.0. An author declares a disk ID and keeps the handle. An OpenFX project stores
	a parameter under a name, which the adapter makes from the disk ID: `p12` for the ID 12.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/adapters/aegrip/ArbitraryType.hpp>
#include <ofxgrip/adapters/aegrip/HostProfile.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <concepts>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The highest disk ID. The lowest is 1. */
inline constexpr ParameterId kMaxDiskId = 9999;

/*! The parameter types. */
enum class ParamType : std::uint8_t {
	FloatSlider = 0,
	Angle,
	Checkbox,
	Popup,
	Color,
	Point,
	Point3D,
	Layer,
	Path,
	Arbitrary,
	TopicStart,
	TopicEnd,
	Button,
};

/*! The name of a parameter type. */
std::string_view toString(ParamType type) noexcept;

// ---- handles ----------------------------------------------------------------------------------------

/*! A declared parameter. `ValueType` is what a read gives, or `void` for a type without a value. */
template <typename V, ParamType T>
struct ParamHandle {
	using ValueType = V;
	static constexpr ParamType kType = T;
	ParameterId id{kParameterIdNone};
};

using FloatSliderParam = ParamHandle<double, ParamType::FloatSlider>;
/*! A slider that shows and gives whole numbers. */
using IntegerSliderParam = ParamHandle<int, ParamType::FloatSlider>;
using AngleParam = ParamHandle<double, ParamType::Angle>;        /*!< Degrees, clockwise. */
using CheckboxParam = ParamHandle<bool, ParamType::Checkbox>;
using PopupParam = ParamHandle<int, ParamType::Popup>;           /*!< The entry's place, from 1. */
using ColorParam = ParamHandle<RGB, ParamType::Color>;           /*!< The control has no alpha. */
using PointParam = ParamHandle<Point2D, ParamType::Point>;       /*!< Layer pixels, y down. */
using Point3DParam = ParamHandle<Point3D, ParamType::Point3D>;   /*!< Layer pixels, y down. */
using LayerParam = ParamHandle<void, ParamType::Layer>;
using PathParam = ParamHandle<void, ParamType::Path>;
using ButtonParam = ParamHandle<void, ParamType::Button>;
using TopicParam = ParamHandle<void, ParamType::TopicStart>;

/*! An arbitrary parameter with an author's value type. */
template <FlatValue T>
struct ArbitraryParam {
	using ValueType = T;
	static constexpr ParamType kType = ParamType::Arbitrary;
	ParameterId id{kParameterIdNone};
};

/*! A parameter's value: a `Value`, or an arbitrary value that never changes. */
struct ParamValue {
	Value value;
	std::shared_ptr<const void> arbitrary;
};

// ---- specifications ---------------------------------------------------------------------------------

/*! An entry of a popup. The host stores its place, so a release only appends entries. The key names
    the entry in code, in presets, and in the adapters. */
struct PopupEntry {
	std::string key;
	std::string label;
	/*! A line between entries. It takes a place, and a user cannot choose it. */
	static PopupEntry separator() { return {}; }
	bool isSeparator() const noexcept { return key.empty() && label.empty(); }
	bool operator==(const PopupEntry&) const = default;
};

/*! A popup entry's label as After Effects can take it. That host gets the labels as one text with `|` between
    them, and reads `(-` as a separator. A declaration keeps the rule, so it fits both hosts. */
std::string popupLabel(std::string label);

/*! How a slider shows its value. OpenFX hosts show the plain number. */
enum class SliderDisplay : std::uint8_t {
	Plain = 0,
	Percent,
	PixelValue,  /*!< 0 to 1, shown in the project's color range. */
};

/*! The layer a layer parameter starts with. */
enum class LayerDefault : std::uint8_t {
	None = 0,
	Self,
};

/*! A declared parameter, as the framework hands it to the host. */
struct ParamSpec {
	ParameterId id{kParameterIdNone};
	ParamType type{ParamType::FloatSlider};
	std::string name;
	/*! A name for code that finds the parameter by text: rules, presets, and the adapters. It is never
	    shown, and it may be empty. */
	std::string key;
	/*! The value a new effect starts with. A point's is a percentage of the layer. A popup's is the
	    entry's place. Empty for a type without a value and for an arbitrary parameter. */
	Value defaultValue;
	/*! The value in a project from before the parameter existed, in the units of `defaultValue`. Without
	    one, such a project gets the default. */
	std::optional<ParamValue> oldProjectValue;

	double min{0};
	double max{100};
	double sliderMin{0};
	double sliderMax{100};
	int precision{2};                          /*!< Decimals shown, 0 to 4. */
	bool integer{false};
	SliderDisplay display{SliderDisplay::Plain};
	std::string label;                         /*!< A checkbox's text, or a button's. */
	std::vector<PopupEntry> entries;
	LayerDefault layer{LayerDefault::None};
	std::shared_ptr<const ArbitraryType> arbitrary;

	int controlWidth{0};                       /*!< The size of the control the effect draws, or 0. */
	int controlHeight{0};

	bool notifies{false};                      /*!< A change calls `Effect::paramChanged`. */
	bool animates{true};
	bool multiline{false};                     /*!< The host's text field takes several lines. */
	bool collapsed{false};                     /*!< A topic starts closed. */
	bool hidden{false};                        /*!< Starts hidden. */
	std::optional<Capability> needs;           /*!< A host without it does not get the parameter. */
	bool actions{false};                       /*!< The popup is a menu of actions. */
	bool framework{false};                     /*!< The framework declares it, under a reserved ID. */

	/*! Whether the effect draws the parameter's control. */
	bool hasControl() const noexcept { return controlWidth != 0 || controlHeight != 0; }
	/*! Whether the parameter is a text, which the host's own field edits. */
	bool isText() const noexcept { return type == ParamType::Arbitrary && arbitrary != nullptr && arbitrary->isPlainText(); }
	/*! What the host shows: the name, or the label of a checkbox or a button without a name. */
	const std::string& shownName() const noexcept { return name.empty() ? label : name; }
	/*! Whether the parameter holds a value a render reads. */
	bool hasValue() const noexcept;
	/*! Whether the host shows this parameter. One it does not show reads as its default. */
	bool isOfferedBy(const HostProfile& profile) const noexcept { return !needs || profile.supports(*needs); }
	/*! The value a new effect starts with on a layer of this size. It also stands in for a parameter the
	    host does not offer. */
	ParamValue initialValue(Point2D layerSize) const;
	/*! The place of a popup entry by its key, from 1. 0 when no entry has it. */
	int entryIndex(std::string_view entryKey) const noexcept;
	/*! The popup entry at a place, or null. */
	const PopupEntry* entry(int index) const noexcept;
	/*! The value brought into the parameter's type and range, or an error for a value of another kind.
	    A slider clamps, an integer slider rounds, and a popup rejects a place without an entry. */
	Result<Value> accept(const Value& value) const;
	/*! `accept` for a value the host holds. A popup's place without an entry, as another release of the
	    effect can store it, gives the default entry. The log states each such place once. */
	Result<Value> acceptStored(const Value& value) const;
};

// ---- declaration ------------------------------------------------------------------------------------

/*! Sets the details of one declared parameter. It converts to the parameter's handle. */
template <typename Handle>
class ParamBuilder {
	static constexpr bool kSlider = std::same_as<Handle, FloatSliderParam> || std::same_as<Handle, IntegerSliderParam>;
	static constexpr bool kPlain =
		Handle::kType != ParamType::Arbitrary && Handle::kType != ParamType::Popup && !std::is_void_v<typename Handle::ValueType>;

public:
	explicit ParamBuilder(ParamSpec& spec) : spec_(&spec) {}
	operator Handle() const noexcept { return Handle{spec_->id}; }  // NOLINT(google-explicit-constructor)

	/*! Names the parameter for rules, presets, and the adapters. */
	ParamBuilder& key(std::string key) { return with([&key](ParamSpec& s) { s.key = std::move(key); }); }
	/*! A change of the parameter calls `Effect::paramChanged`. */
	ParamBuilder& notifies() { return with([](ParamSpec& s) { s.notifies = true; }); }
	/*! The parameter has no keyframes. */
	ParamBuilder& notAnimated() { return with([](ParamSpec& s) { s.animates = false; }); }
	/*! The parameter starts hidden. */
	ParamBuilder& hidden() { return with([](ParamSpec& s) { s.hidden = true; }); }
	/*! The effect draws the parameter's control in the Effect Controls panel. `Effect::createControl` makes
	    it. The size is in the panel's pixels. A host without such controls shows its own one, and none for
	    an arbitrary parameter. A text always has the host's own field, and the effect's control is not
	    made. */
	ParamBuilder& control(int width, int height) requires(!std::is_void_v<typename Handle::ValueType>)
	{
		return with([=](ParamSpec& s) {
			s.controlWidth = width;
			s.controlHeight = height;
		});
	}
	/*! The host's field for a text takes several lines. AEGrip has no such statement, so a control of two
	    rows' height or more and a default of several lines state it too. */
	ParamBuilder& multiline() requires(Handle::kType == ParamType::Arbitrary)
	{
		return with([](ParamSpec& s) { s.multiline = true; });
	}
	/*! A host without the capability does not get the parameter. */
	ParamBuilder& needs(Capability capability) { return with([capability](ParamSpec& s) { s.needs = capability; }); }

	/*! The values the parameter accepts. The slider takes the same range until `slider` sets another. */
	ParamBuilder& range(double min, double max) requires kSlider
	{
		return with([=](ParamSpec& s) {
			s.min = s.sliderMin = min;
			s.max = s.sliderMax = max;
		});
	}
	/*! The part of the range the slider covers. */
	ParamBuilder& slider(double min, double max) requires kSlider
	{
		return with([=](ParamSpec& s) {
			s.sliderMin = min;
			s.sliderMax = max;
		});
	}
	/*! The decimals shown, 0 to 4. */
	ParamBuilder& precision(int decimals) requires std::same_as<Handle, FloatSliderParam>
	{
		return with([decimals](ParamSpec& s) { s.precision = decimals; });
	}
	ParamBuilder& display(SliderDisplay display) requires kSlider
	{
		return with([display](ParamSpec& s) { s.display = display; });
	}
	/*! The value a new effect starts with. A point takes percentages of the layer's size. */
	template <typename V = typename Handle::ValueType>
	ParamBuilder& defaultValue(V value) requires(kPlain && std::same_as<V, typename Handle::ValueType>)
	{
		return with([&value](ParamSpec& s) { s.defaultValue = Value(std::move(value)); });
	}
	/*! The value a new effect starts with, in place of the type's own default. */
	template <typename V = typename Handle::ValueType>
	ParamBuilder& defaultValue(V value) requires(Handle::kType == ParamType::Arbitrary && std::same_as<V, typename Handle::ValueType>)
	{
		return with([&value](ParamSpec& s) { s.arbitrary = std::make_shared<ArbitraryTypeOf<V>>(std::move(value)); });
	}
	ParamBuilder& defaultValue(int value) requires std::same_as<typename Handle::ValueType, double>
	{
		return defaultValue(static_cast<double>(value));
	}
	/*! The entry a new effect starts with. The first one is the default. An unknown key fails the
	    declaration. */
	ParamBuilder& defaultEntry(std::string_view key) requires std::same_as<Handle, PopupParam>
	{
		return with([key](ParamSpec& s) { s.defaultValue = Value(s.entryIndex(key)); });
	}
	/*! The value in a project from before the parameter existed, where the default would change the
	    picture. */
	template <typename V = typename Handle::ValueType>
	ParamBuilder& valueInOldProjects(V value) requires(kPlain && std::same_as<V, typename Handle::ValueType>)
	{
		return with([&value](ParamSpec& s) { s.oldProjectValue = ParamValue{Value(std::move(value)), nullptr}; });
	}
	template <typename V = typename Handle::ValueType>
	ParamBuilder& valueInOldProjects(V value) requires(Handle::kType == ParamType::Arbitrary && std::same_as<V, typename Handle::ValueType>)
	{
		return with([&value](ParamSpec& s) { s.oldProjectValue = ParamValue{{}, std::make_shared<const V>(std::move(value))}; });
	}
	/*! The popup is a menu of actions and holds no value: the host neither saves nor undoes the chosen row,
	    and a pick alone renders nothing. `MenuFeature` uses it. */
	ParamBuilder& actions() requires std::same_as<Handle, PopupParam>
	{
		return with([](ParamSpec& s) { s.actions = true; });
	}
	ParamBuilder& entryInOldProjects(std::string_view key) requires std::same_as<Handle, PopupParam>
	{
		return with([key](ParamSpec& s) { s.oldProjectValue = ParamValue{Value(s.entryIndex(key)), nullptr}; });
	}
	ParamBuilder& defaultLayer(LayerDefault layer) requires std::same_as<Handle, LayerParam>
	{
		return with([layer](ParamSpec& s) { s.layer = layer; });
	}
	/*! The text beside a checkbox or on a button. */
	ParamBuilder& label(std::string text) requires(std::same_as<Handle, CheckboxParam> || std::same_as<Handle, ButtonParam>)
	{
		return with([&text](ParamSpec& s) { s.label = std::move(text); });
	}

private:
	template <typename Change>
	ParamBuilder& with(Change change)
	{
		change(*spec_);
		return *this;
	}
	ParamSpec* spec_;
};

/*! Receives the declarations in `Effect::declareParams`, in the order the host shows them. */
class ParamDeclarations {
public:
	ParamBuilder<FloatSliderParam> floatSlider(ParameterId id, std::string name);
	ParamBuilder<IntegerSliderParam> integerSlider(ParameterId id, std::string name);
	ParamBuilder<AngleParam> angle(ParameterId id, std::string name);
	ParamBuilder<CheckboxParam> checkbox(ParameterId id, std::string name);
	ParamBuilder<PopupParam> popup(ParameterId id, std::string name, std::vector<PopupEntry> entries);
	ParamBuilder<ColorParam> color(ParameterId id, std::string name);
	ParamBuilder<PointParam> point(ParameterId id, std::string name);
	/*! The host stores the point as percentages of the layer, and its control shows them. */
	ParamBuilder<Point3DParam> point3D(ParameterId id, std::string name);
	ParamBuilder<LayerParam> layer(ParameterId id, std::string name);
	/*! A mask in After Effects. OpenFX has none, so the user draws a path in the viewer while the checkbox
	    beside the parameter is on. The project keeps it, and it animates. */
	ParamBuilder<PathParam> path(ParameterId id, std::string name);
	ParamBuilder<ButtonParam> button(ParameterId id, std::string name);
	template <FlatValue T>
	ParamBuilder<ArbitraryParam<T>> arbitrary(ParameterId id, std::string name)
	{
		ParamSpec& spec = add(ParamType::Arbitrary, id, std::move(name));
		spec.arbitrary = std::make_shared<ArbitraryTypeOf<T>>();
		return ParamBuilder<ArbitraryParam<T>>(spec);
	}
	/*! A topic that holds what `contents` declares. It takes two IDs, as
	    After Effects stores its start and its end. */
	TopicParam topic(ParameterId startId, ParameterId endId, std::string name, const std::function<void()>& contents, bool collapsed = false);
	/*! Reserves the ID of a parameter that an earlier release had, so nothing uses it again. */
	void retired(ParameterId id) { retired_.push_back(id); }

	/*! The declarations so far, in order. */
	std::deque<ParamSpec>& specs() noexcept { return specs_; }

private:
	friend class ParamTable;
	friend class EffectDeclaration;
	ParamSpec& add(ParamType type, ParameterId id, std::string name);
	// A builder points at a specification, so the container must not move one.
	std::deque<ParamSpec> specs_;
	std::vector<ParameterId> retired_;
	bool framework_{false};
};

/*! The checked parameters. */
class ParamTable {
public:
	/*! Takes the declarations. `problems` receives every fault, and the table is usable only when it
	    stays empty. */
	static ParamTable build(ParamDeclarations declarations, std::vector<Error>& problems);

	const std::deque<ParamSpec>& specs() const noexcept { return specs_; }
	/*! A parameter by its disk ID, or null. */
	const ParamSpec* find(ParameterId id) const noexcept;
	/*! A parameter by its key, or null. */
	const ParamSpec* findKey(std::string_view key) const noexcept;

private:
	std::deque<ParamSpec> specs_;
	std::map<ParameterId, const ParamSpec*> byId_;
	std::map<std::string, const ParamSpec*, std::less<>> byKey_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
