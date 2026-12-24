// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Manifest.hpp
	@brief The effect manifest: the data record that declares an effect's identity, version,
	       capabilities, clips, and parameters.

	Introduced in OfxGrip 0.1.0. The manifest is OfxGrip's form of FxGrip's registration record and
	parameter configuration dictionaries (`FxGripTypes.h`). It is authored in C++ with the static
	factories on `ParameterSpec`, or loaded from JSON (`ManifestJson.hpp`). The OFX adapter lowers it
	to descriptors at describe time, and the extension bus hands it to observers before lowering so
	they can add or edit records, as FxGrip's add-parameters notification does.

	Parameter identity is declared, never derived: every parameter has a numeric `id` and a string
	`key`. `EffectManifest::validate` checks both for uniqueness, keeps the reserved range for the
	framework, and checks option keys and host limits.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Flags.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>
#include <ofxgrip/core/Watermark.hpp>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The kind of a parameter. The numbers 0 to 19 mirror FxGrip's `FxParameterType` for the FxPlug
    native kinds, and 120 and up mirror FxGrip's custom controls, so a record converts between the
    two frameworks without a table. */
enum class ParameterType : std::int16_t {
	None = 0,
	Angle = 1,
	RGBA = 2,
	RGB = 3,
	Custom = 4,
	Float = 5,
	FontMenu = 6,
	Gradient = 7,
	Help = 8,
	Histogram = 9,
	ImageRef = 10,
	Int = 11,
	PathID = 12,
	Percent = 13,
	Point = 14,
	Menu = 15,
	PushButton = 16,
	String = 17,
	Toggle = 18,
	Group = 19,
	Point3D = 20,
	Blob = 21,       /*!< A byte-string value. Named `Blob`, as `ValueKind` is, because GCC's -Wshadow objects to `Bytes`. */

	Section = 120,
	Random = 121,
	Capsule = 122,
	Banner = 123,
	Presets = 124,
	Status = 125,
	Progress = 126,
	Switch = 127,
	Divider = 128,
	WebView = 129,
	VideoView = 130,
	LiveImage = 131,
	TrackingOpacity = 132,
	Analyzer = 133,
	ObjectTracker = 134,
};

/*! The type-key string of a parameter type (`"float"`, `"menu"`, `"section"`, …), as FxGrip
    writes it in a configuration record. */
std::string_view toString(ParameterType type) noexcept;
/*! Parses a type-key string. `"integer"` and `"int"` both parse as `Int`; `"button"` as
    `PushButton`; `"toggle"` and `"bool"` as `Toggle`; `"menu"` and `"choice"` as `Menu`. */
bool parseParameterType(std::string_view text, ParameterType& out) noexcept;
/*! Whether a parameter of this type carries a value that belongs in the render snapshot. Groups,
    buttons, help, and the display-only controls carry none. */
bool parameterTypeHasValue(ParameterType type) noexcept;
/*! Whether the type is a container whose children are declared under it. */
constexpr bool parameterTypeIsGroup(ParameterType type) noexcept
{
	return type == ParameterType::Group || type == ParameterType::Section;
}

/*! One option of a choice parameter. The key is stable across versions; the host index is
    generated from the option order. */
struct ChoiceOption {
	std::string key;
	std::string label;
	bool operator==(const ChoiceOption&) const = default;
};

/*! A per-host override of a parameter record. The host name is a profile family name such as
    `"resolve"`, `"nuke"`, `"natron"`, or `"ofx"` for every OpenFX host. */
struct HostOverride {
	bool exclude{false};             /*!< The parameter is not declared on this host. */
	std::optional<std::string> label; /*!< A different label on this host. */
	bool operator==(const HostOverride&) const = default;
};

/*! The edits a choice or toggle applies to other parameters when it changes: FxGrip's target
    preset. Every map is keyed by the target parameter's key. The sections apply in the order
    values, flags, tags, meta, labels; labels go last because some hosts misreport a string
    parameter when its label changes earlier in the same pass. Flag entries use the `parseFlags`
    syntax (`"+hidden"`, `"-disabled"`), applied over the target's current host flags. */
struct TargetPreset {
	std::map<std::string, Value> values;
	std::map<std::string, std::vector<std::string>> flags;
	std::map<std::string, std::vector<std::string>> tags;
	std::map<std::string, std::map<std::string, Value>> meta;
	std::map<std::string, std::string> labels;
	bool empty() const noexcept { return values.empty() && flags.empty() && tags.empty() && meta.empty() && labels.empty(); }
	bool operator==(const TargetPreset&) const = default;
};

/*! The declaration of one parameter. */
struct ParameterSpec {
	ParameterId id{kParameterIdNone};
	std::string key;                       /*!< The OFX parameter name and the preset key. */
	ParameterType type{ParameterType::None};
	std::string label;
	std::string hint;
	ParameterId parent{kParameterIdRoot};  /*!< The containing group, or the root. */

	Value defaultValue;
	Value resetValue;                      /*!< The value a reset restores; empty means the default. */
	std::vector<double> minimum;           /*!< Per-dimension hard minimum; empty means unbounded. */
	std::vector<double> maximum;
	std::vector<double> displayMinimum;    /*!< Per-dimension slider minimum; empty means the hard range. */
	std::vector<double> displayMaximum;
	double increment{0};                   /*!< The drag increment; 0 means the host default. */
	int digits{2};                         /*!< Decimal digits for a double. */

	HostFlags hostFlags;
	AppFlags appFlags;
	std::vector<ChoiceOption> options;
	std::vector<std::string> tags;
	std::map<std::string, Value> meta;
	std::string visibleWhen;               /*!< A visibility rule (phase 1). Empty means always. */
	std::string enabledWhen;               /*!< An enablement rule (phase 1). Empty means always. */
	std::map<std::string, HostOverride> hosts;
	/*! Target presets keyed by the option key of a choice, or `"true"` and `"false"` for a
	    toggle. Applied by the meta extension on a user change (phase 1). */
	std::map<std::string, TargetPreset> targetPresets;
	std::string selector;                  /*!< The click action name of a push button. */
	/*! An RGB parameter's alpha source: a Float or Percent parameter, read at the same time into the
	    render snapshot's RGBA value. FxGrip's `FxGripRGBParameter.alphaParameter`. Introduced in
	    OfxGrip 0.5.0. */
	ParameterId alphaParameter{kParameterIdNone};
	/*! An RGB parameter's alpha when no source is bound. FxGrip's `FxGripRGBParameter.alpha`.
	    Introduced in OfxGrip 0.5.0. */
	double alpha{1.0};
	std::vector<ParameterSpec> children;   /*!< Declared under a group; flattened at validation. */

	/*! Whether the parameter belongs in the render snapshot: it has a value and lacks `NoState`. */
	bool hasState() const noexcept;
	/*! The option index of a stable key, or -1. */
	int optionIndex(std::string_view optionKey) const noexcept;
	/*! The stable key of an option index, or empty. */
	std::string_view optionKey(int index) const noexcept;
	/*! The number of value dimensions: 1 for scalars, 2 for points, 3 for 3D points and RGB, 4 for
	    RGBA, 0 for everything without a numeric value. */
	int dimensions() const noexcept;

	/*! Factories for the common kinds. Each sets `id`, `key`, `type`, `label`, and the default. */
	static ParameterSpec floatParam(ParameterId id, std::string key, std::string label, double defaultValue, double minimum, double maximum);
	static ParameterSpec intParam(ParameterId id, std::string key, std::string label, int defaultValue, int minimum, int maximum);
	static ParameterSpec boolParam(ParameterId id, std::string key, std::string label, bool defaultValue);
	static ParameterSpec angleParam(ParameterId id, std::string key, std::string label, double defaultValue);
	static ParameterSpec percentParam(ParameterId id, std::string key, std::string label, double defaultValue);
	static ParameterSpec pointParam(ParameterId id, std::string key, std::string label, Point2D defaultValue);
	static ParameterSpec rgbParam(ParameterId id, std::string key, std::string label, RGB defaultValue);
	static ParameterSpec rgbaParam(ParameterId id, std::string key, std::string label, RGBA defaultValue);
	static ParameterSpec stringParam(ParameterId id, std::string key, std::string label, std::string defaultValue);
	static ParameterSpec menuParam(ParameterId id, std::string key, std::string label, std::vector<ChoiceOption> options, int defaultIndex = 0);
	static ParameterSpec buttonParam(ParameterId id, std::string key, std::string label, std::string selector = {});
	/*! A random integer: FxGrip's `FxGripRandomParameter`. `minimum` and `maximum` bound the value
	    and the draws of a `rerollButton`. Introduced in OfxGrip 0.5.0. */
	static ParameterSpec randomParam(ParameterId id, std::string key, std::string label, int defaultValue = 0, int minimum = 0,
	                                 int maximum = 2147483647);
	/*! The push button that draws a new value for `random`, FxGrip's reload button. A click writes a
	    uniform draw in the parameter's range at the click's time. The button's `meta` key `reroll`
	    names the Random parameter. Introduced in OfxGrip 0.5.0. */
	static ParameterSpec rerollButton(ParameterId id, const ParameterSpec& random, std::string label = "Randomize");
	static ParameterSpec groupParam(ParameterId id, std::string key, std::string label, std::vector<ParameterSpec> children = {});
	/*! A font family menu. The value is the family name. Empty `options` list the system's
	    families at describe (`FontCatalog.hpp`). A host without string-valued choices stores an
	    index, and the adapter keeps the family name in a hidden string beside the menu.
	    Introduced in OfxGrip 0.5.0. */
	static ParameterSpec fontParam(ParameterId id, std::string key, std::string label, std::string defaultFamily = {});
	/*! A path. The value is base64 of `PathData::encode`, the text a Custom parameter holds.
	    Introduced in OfxGrip 0.5.0. */
	static ParameterSpec pathParam(ParameterId id, std::string key, std::string label, std::string defaultText = {});
	/*! A color gradient. The value is base64 of `GradientData::encode`. Empty text reads as black
	    to white. Introduced in OfxGrip 0.5.0. */
	static ParameterSpec gradientParam(ParameterId id, std::string key, std::string label, std::string defaultText = {});
	/*! Histogram levels. The value is base64 of `HistogramLevels::encode`. Empty text reads as
	    levels that change nothing. Introduced in OfxGrip 0.5.0. */
	static ParameterSpec histogramParam(ParameterId id, std::string key, std::string label, std::string defaultText = {});
	/*! An object tracker. The value is base64 of `ObjectTrackerData::encode`: the configuration,
	    the region, and the samples the analysis pass writes. Empty text reads as the defaults.
	    Introduced in OfxGrip 0.5.0. */
	static ParameterSpec trackerParam(ParameterId id, std::string key, std::string label, std::string defaultText = {});

	/*! Chaining setters. */
	ParameterSpec& withHint(std::string text);
	ParameterSpec& withDisplayRange(double minimum, double maximum);
	ParameterSpec& withFlags(HostFlags host, AppFlags app = {});
	ParameterSpec& withTags(std::vector<std::string> list);
	ParameterSpec& withMeta(std::string name, Value value);
	ParameterSpec& withParent(ParameterId groupId);
	ParameterSpec& withVisibleWhen(std::string rule);
	ParameterSpec& withEnabledWhen(std::string rule);
	ParameterSpec& withHost(std::string host, HostOverride override);
	ParameterSpec& withTargetPreset(std::string option, TargetPreset preset);
	ParameterSpec& withResetValue(Value value);
};

/*! The declaration of an input clip. The output clip is implicit. */
struct ClipSpec {
	std::string name;                      /*!< `"Source"` for the filter input, `"Mask"`, … */
	std::string label;
	bool optional{false};
	bool isMask{false};
	bool temporalAccess{false};            /*!< The effect fetches frames at other times. */
	std::vector<Components> components{Components::RGBA};
	bool operator==(const ClipSpec&) const = default;
};

/*! What the effect can do, which the adapter declares to the host. The GPU flags are the paths
    the effect's kernels resolve on; the engine computes them in phase 3. */
struct Capabilities {
	bool supportsTiles{true};
	bool supportsMultiResolution{true};
	bool temporalClipAccess{false};
	bool hostFrameThreading{true};
	bool noSpatialAwareness{false};        /*!< Resolve runs such effects during LUT generation. */
	bool fieldRenderTwiceAlways{false};
	ThreadSafety threadSafety{ThreadSafety::FullySafe};
	std::vector<BitDepth> depths{BitDepth::UInt8, BitDepth::UInt16, BitDepth::Float};
	bool cpuRender{true};
	bool metalRender{false};
	bool cudaRender{false};
	bool cudaStream{false};
	bool openCLRender{false};
	bool openGLRender{false};
	/*! The effect reads the colourspace of its frames. The adapter declares OpenFX colour
	    management where the host offers it and adds the Color Space parameter, and the render
	    snapshot carries the colourspace name. Introduced in OfxGrip 0.5.0. */
	bool colorManagement{false};
	bool operator==(const Capabilities&) const = default;
};

/*! Who the effect is. */
struct EffectIdentity {
	std::string ofxId;                     /*!< Reverse-DNS identifier, for example `com.vendor.Glow`. */
	std::string uuid;                      /*!< The FxGrip-style UUID, shared with presets. */
	std::string name;                      /*!< The display label. */
	std::string shortName;
	std::string grouping;                  /*!< The menu group, for example `"OfxGrip"`. */
	std::string description;
	std::string author;                    /*!< Written into presets as the plug-in author. */
	std::string productId;                 /*!< Written into presets as the product ID. */
	EffectKind kind{EffectKind::Filter};
	std::vector<EffectKind> extraContexts; /*!< Further OFX contexts the effect also supports. */
	bool operator==(const EffectIdentity&) const = default;
};

/*! One migration step, run when a saved instance's schema version is older. A rename copies the
    value of a still-declared old parameter (keep it declared, hidden, and `NoState` so the host
    persists it) into the new parameter once, then the stored schema version advances. Value
    transforms beyond renames run in the effect's `onMigrate` hook. */
struct Migration {
	unsigned fromSchemaVersion{0};
	std::map<std::string, std::string> renames;  /*!< old key → new key */
	bool operator==(const Migration&) const = default;
};

/*! A preset declared in the manifest, keyed by parameter key. Resolved to a `Preset` by ID at
    runtime. The tag names the presets control it lists under. */
struct ManifestPreset {
	std::string name;
	std::string tag;
	std::map<std::string, Value> values;
	std::map<std::string, std::vector<std::string>> tags;
	std::map<std::string, std::map<std::string, Value>> meta;
	bool operator==(const ManifestPreset&) const = default;
};

/*! One row of the About menu. */
struct AboutEntry {
	enum class Kind : std::uint8_t { Link = 0, Separator, Text, Dialog };
	Kind kind{Kind::Link};
	std::string label;
	std::string url;                       /*!< The link to open. */
	std::vector<std::string> fallbacks;    /*!< Further links tried when the first fails. */
	std::string dialogText;                /*!< The message a dialog row shows. */
	bool operator==(const AboutEntry&) const = default;
};

/*! The About menu an effect presents as a choice parameter. Empty entries mean no menu. */
struct AboutMenu {
	std::string name{"About"};
	std::string mainText;                  /*!< A non-actionable first row. */
	std::vector<AboutEntry> entries;
	bool empty() const noexcept { return entries.empty() && mainText.empty(); }
	bool operator==(const AboutMenu&) const = default;
};

/*! The settings a licensing provider is created with: the manifest's `licensing.settings` map.
    Introduced in OfxGrip 0.4.0. */
using LicensingSettings = std::map<std::string, Value>;

/*! The manifest's licensing declaration. Introduced in OfxGrip 0.4.0. An empty `provider`
    declares no licensing and loads no licensing extension. */
struct LicensingSpec {
	std::string provider;                 /*!< The registry name of the provider. */
	std::string productId;                /*!< Empty means the manifest UUID. */
	std::string productVersion;           /*!< Empty means the manifest version. */
	std::string licensedVersion;          /*!< The major a license must cover; empty shares one status, `*` means the manifest major. */
	std::string releaseDate;              /*!< ISO 8601 date of this build; empty skips the update window. */
	bool watermarkUnlicensed{true};
	bool watermarkTrial{false};
	std::optional<WatermarkConfiguration> unlicensedWatermark;
	std::optional<WatermarkConfiguration> trialWatermark;
	bool showBuyButton{true};
	bool showProductButton{true};
	bool autoChecking{true};
	LicensingSettings settings;           /*!< Passed to the provider's factory. */
	bool operator==(const LicensingSpec&) const = default;
	bool empty() const noexcept { return provider.empty(); }
};

/*! An effect manifest. */
struct EffectManifest {
	unsigned schemaVersion{1};
	EffectIdentity identity;
	Version version{1, 0, 0};
	std::vector<unsigned> deprecatedMajors;
	Capabilities capabilities;
	std::vector<ClipSpec> clips;
	std::vector<ParameterSpec> parameters;
	std::vector<Migration> migrations;
	std::vector<std::string> priorUuids;   /*!< Earlier identities whose presets still apply. */
	std::vector<ManifestPreset> presets;   /*!< Built-in presets, listed by the presets control. */
	AboutMenu about;                       /*!< The About menu; empty means none. */
	/*! Free-form effect properties for extensions. The framework reads `manageMeta` and
	    `manageVisibility` (both default true), and `internationalize`, `debugMenu`,
	    `trackInstances`, `regression`, `analysis`, `channel`, `physicsBake`, and `scene` (all
	    default false), to decide which framework extensions to load on an instance. */
	std::map<std::string, Value> properties;
	LicensingSpec licensing;               /*!< The licensing declaration; empty means none. */
	/*! A property as a boolean, or `fallback` when absent. */
	bool property(std::string_view name, bool fallback) const;

	/*! Checks the manifest. The first failure is returned with context tags naming the parameter. */
	Error validate() const;
	/*! Every parameter in declaration order with groups flattened, each child's `parent` set. */
	std::vector<ParameterSpec> flattenedParameters() const;
	/*! Applies each choice and toggle's target preset for its default to the declarations, as
	    FxGrip's `applyTargetPresetDefaults:` does, so a new instance starts in the state the
	    default selection describes. In declaration order:

	    - values → the target's default;
	    - flags → the target's host flags, in the `parseFlags` syntax;
	    - tags → the target's tags, replaced;
	    - meta → the target's meta entries;
	    - labels → the target's label.

	    A target key the manifest lacks is skipped. Returns the number of presets applied. The
	    plug-in slot calls it once, at the first describe. Introduced in OfxGrip 0.5.0. */
	std::size_t applyTargetPresetDefaults();
	/*! The parameter with an ID, searching groups, or null. */
	const ParameterSpec* find(ParameterId id) const noexcept;
	/*! The parameter with a key, searching groups, or null. */
	const ParameterSpec* find(std::string_view key) const noexcept;
	/*! The clip with a name, or null. */
	const ClipSpec* findClip(std::string_view name) const noexcept;
	/*! The input clips of the effect's own kind: `clipsFor(identity.kind)`. */
	std::vector<ClipSpec> effectiveClips() const;
	/*! The input clips the effect has in a context.
	    @discussion OpenFX requires certain clips in each context: `Source` in a filter and a
	    retimer, `SourceFrom` and `SourceTo` in a transition, `Source` and an alpha `Brush` in a
	    paint effect. A required clip the manifest does not declare is added, and the required
	    clips then come first in the order above. A clip that another
	    supported context requires, and this one does not, belongs to that context and is left
	    out. Every other declared clip is optional, as OpenFX requires outside the General
	    context. A General context has the declared clips as they are, or the standard clips of
	    the effect's kind when `clips` is empty.

	    Each ImageRef parameter adds an optional clip named by its key and labeled with its
	    label, unless a clip already has the name, so `RenderContext::input(key)` reads the image
	    it refers to (FxGrip's image well).

	    A retimer reads its source at other times, so its `Source` has temporal access.
	    Introduced in OfxGrip 0.5.0. */
	std::vector<ClipSpec> clipsFor(EffectKind context) const;
	/*! Whether the effect declares a context, as its kind or among `identity.extraContexts`.
	    Introduced in OfxGrip 0.5.0. */
	bool supportsContext(EffectKind context) const noexcept;
};

OFXGRIP_NAMESPACE_END
