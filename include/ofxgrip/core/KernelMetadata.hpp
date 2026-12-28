// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelMetadata.hpp
	@brief The metadata block a kernel's Slang source carries: the parameters it declares, the
	       keys that bind them to its globals, and its color space.

	Introduced in OfxGrip 0.4.0. This is FxGrip's `FxGripShaderMetadata` read from a Slang
	source. A metadata block is a block comment whose opener starts a line and is followed by the
	word `FxGripShader`; the body is JSON5, so it accepts unquoted keys, trailing commas, single
	quotes, and `//` comments. A source may hold several blocks: their `parameters`,
	`values`, `frames`, `placements`, and `drawAreas` arrays concatenate in source order, and any other top-level key may appear in one block only.

	A parameter record uses the manifest's JSON vocabulary (`ManifestJson.hpp`) plus four keys:

	- `key` → the parameter's key and the Slang identifier of the global it binds to.
	- `constant` → the value binds a specialization constant named by `key`.
	- `allowContinuousConstant` → a float type may bind a specialization constant.
	- `pixelUnits` → the render converts the value to destination pixels. A number is a length in
	  image-space units. A point becomes the pixel it names, in the space of `gripImagePixel`. It
	  requires `key`.

	A point's default is `default` in canonical coordinates, or `x` and `y` as fractions of the
	project.

	- `visibleWhen`, `enabledWhen` → the rules that show and enable the parameter (`Rules.hpp`).
	- `gradientsamples` → the texels of a gradient's texture, 256 when the record has none.

	A record of the `frames` array names a frame of the source clip at another time, and has these
	keys and no other:

	- `key` → the Slang identifier of the `Texture2D` the frame binds to. No parameter and no other
	  frame has it.
	- `offset` → the number of frames from the render time, a nonzero integer. A negative offset is
	  earlier.
	- `offsetParameter` → the key of an integer parameter the offset is multiplied by. Optional.

	A record of the `values` array is a number the effect computes for the render, with no parameter in
	the host. The effect sets it with `setKernelValue`, and it is zero until then. It has a `key` that
	nothing else has and a `type` that holds numbers, and takes `constant`, `allowContinuousConstant`,
	and `pixelUnits`. A frame, a placement, or a draw area can name it where it can name a parameter.
	A value of the type `imageref` is an image the effect draws for the render, and binds to a
	`Texture2D`.

	A record of the `placements` array shows an image parameter's image at a point and a scale, and
	has these keys and no other:

	- `image` → the key of the image parameter. An image has one placement.
	- `position` → the key of a point parameter, the center of the image.
	- `scale` → the key of a float or percent parameter, 1 for the image's own size. Optional. A scale
	  of 0 or less hides the image.

	A record of the `drawAreas` array says where the kernel draws. The output grows to hold it. It has
	one of these forms:

	- `corners` → the keys of two point parameters, at opposite corners in either order.
	- `center` and `radius` → the key of a point parameter, and the key of a float or integer
	  parameter that holds a length in image-space units.
*/
#pragma once

#include <ofxgrip/core/ColorGamut.hpp>
#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Gradient.hpp>
#include <ofxgrip/core/ParameterType.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The word that marks a metadata block. */
inline constexpr std::string_view kKernelMetadataMarker = "FxGripShader";

/*! The transfer value for a kernel that computes on encoded components. */
inline constexpr std::string_view kKernelTransferGamma = "gamma";
/*! The primaries value for a kernel that accepts the host's primaries. */
inline constexpr std::string_view kKernelPrimariesHost = "host";

/*! The color space a kernel computes in.

    - `transfer` → `linear`, `gamma`, or a transfer name `colorTransferNamed` knows.
    - `primaries` → `host`, or a gamut name `colorPrimariesNamed` knows. It is `host` when the
      block declares none.

    The scanner rejects any other value. */
struct KernelColorSpace {
	std::string transfer{"linear"};
	std::string primaries{"host"};

	/*! The space the kernel computes in on a host whose frames are in `host`. `host` primaries
	    keep the host's gamut. `gamma` keeps the host's transfer when the host's frames are
	    encoded, and is sRGB when they are linear. An unknown name keeps the host's value.
	    Introduced in OfxGrip 0.5.0. */
	ColorSpace resolve(const ColorSpace& host) const noexcept;
	bool operator==(const KernelColorSpace&) const = default;
};

/*! How one parameter binds to the kernel's globals. */
struct KernelBinding {
	ParameterId id{kParameterIdNone};
	std::string key;                     /*!< The Slang identifier. */
	ParameterType type{ParameterType::None};
	bool constant{false};
	bool pixelUnits{false};
	bool allowContinuousConstant{false};
	bool computed{false};                /*!< A record of `values`: no parameter has the ID. Introduced in OfxGrip 0.5.0. */
	bool operator==(const KernelBinding&) const = default;
};

/*! One parameter record of a metadata block. The scanner reads the fields a kernel needs. The rest
    of the record stays in `json`, which an effect model lowers to its own parameter
    (`KernelManifest.hpp`). Introduced in OfxGrip 0.5.0. */
struct KernelParameter {
	ParameterId id{kParameterIdNone};
	std::string key;                        /*!< The record's key, or one derived from its label. */
	bool derivedKey{false};                 /*!< The key is derived, so the record binds no global. */
	ParameterType type{ParameterType::None};
	std::string label;
	Value defaultValue;
	/*! The default of a point is a fraction of the project. Introduced in OfxGrip 0.5.0. */
	bool fractionalDefault{false};
	std::vector<double> minimum;            /*!< Per component; empty for no limit. */
	std::vector<double> maximum;
	bool constant{false};
	bool pixelUnits{false};
	bool allowContinuousConstant{false};
	std::string hint;
	std::vector<double> displayMinimum;     /*!< The slider's range, per component. */
	std::vector<double> displayMaximum;
	std::optional<double> increment;        /*!< The drag step: the key `increment`, or FxGrip's `delta`. */
	std::optional<int> digits;
	std::vector<ChoiceOption> options;      /*!< A menu's. */
	std::vector<CurveChannel> curves;       /*!< A curve set's. */
	std::vector<std::string> flags;         /*!< The names of the flags the record turns on, in lower case. */
	std::string visibleWhen;                /*!< The rule that shows the parameter (`Rules.hpp`). Introduced in OfxGrip 0.5.0. */
	std::string enabledWhen;                /*!< The rule that enables the parameter. Introduced in OfxGrip 0.5.0. */
	int gradientSamples{kGradientTextureWidth}; /*!< The texels of a gradient's texture: FxGrip's `gradientsamples`. Introduced in OfxGrip 0.5.0. */
	std::vector<KernelParameter> children;  /*!< The records nested in a group. */
	std::string json;                       /*!< The whole record as JSON text, its children included. */
};

/*! One frame of the source clip at another time. Introduced in OfxGrip 0.5.0. */
struct KernelFrame {
	std::string key;                             /*!< The Slang identifier of its texture. */
	int offset{0};                               /*!< Frames from the render time. */
	ParameterId offsetParameter{kParameterIdNone}; /*!< The integer the offset is multiplied by, or none. */
	bool operator==(const KernelFrame&) const = default;
};

/*! Where the output shows an image parameter's image. Introduced in OfxGrip 0.5.0. */
struct KernelPlacement {
	ParameterId image{kParameterIdNone};
	ParameterId position{kParameterIdNone};
	ParameterId scale{kParameterIdNone};         /*!< None is the image's own size. */
	bool operator==(const KernelPlacement&) const = default;
};

/*! A region the kernel draws in: a rectangle between two corners, or a circle. Introduced in OfxGrip
    0.5.0. */
struct KernelDrawArea {
	ParameterId first{kParameterIdNone};         /*!< A corner, or the center. */
	ParameterId second{kParameterIdNone};        /*!< The opposite corner, or none. */
	ParameterId radius{kParameterIdNone};        /*!< The circle's radius, or none. */
	bool operator==(const KernelDrawArea&) const = default;
};

/*! The scanned metadata. */
struct KernelMetadata {
	KernelColorSpace colorSpace;
	std::vector<KernelParameter> parameters; /*!< In source order, groups nested. */
	std::vector<KernelBinding> bindings;    /*!< One per keyed parameter, groups flattened, then one per computed value. */
	std::vector<KernelFrame> frames;        /*!< In source order. Introduced in OfxGrip 0.5.0. */
	std::vector<KernelPlacement> placements; /*!< In source order. Introduced in OfxGrip 0.5.0. */
	std::vector<KernelDrawArea> drawAreas;  /*!< In source order. Introduced in OfxGrip 0.5.0. */
	std::map<std::string, Value> properties; /*!< Other top-level keys, as scalars or JSON text. */
	int blockCount{0};
	/*! The words of the parameter records that OfxGrip does not read, as `<parameter>.<word>`.
	    Introduced in OfxGrip 0.5.0. */
	std::vector<std::string> unreadWords;

	/*! Scans every metadata block of a source. No block → an empty result and success. A block
	    that does not parse → `ErrorCode::Codec`; a record that breaks a rule →
	    `ErrorCode::InvalidParameter`; a field of the wrong type → `ErrorCode::InvalidManifest`. */
	static Error scan(std::string_view source, KernelMetadata& out);

	/*! The binding whose key matches, or null. */
	const KernelBinding* bindingForKey(std::string_view key) const noexcept;
	const KernelBinding* bindingForId(ParameterId id) const noexcept;
	/*! The record with an identifier, in a group or not, or null. */
	const KernelParameter* parameter(ParameterId id) const noexcept;
	/*! The placement of an image parameter, or null. Introduced in OfxGrip 0.5.0. */
	const KernelPlacement* placementOf(ParameterId image) const noexcept;
	/*! The place in `frames` of the frame whose key matches, or -1. Introduced in OfxGrip 0.5.0. */
	int frameIndexForKey(std::string_view key) const noexcept;
	/*! The keys of the constant parameters, in declaration order. */
	std::vector<std::string> constantKeys() const;
};

/*! Rewrites JSON5 text as JSON: unquoted keys quoted, single-quoted strings double-quoted,
    comments removed, trailing commas dropped, and bare leading or trailing decimal points
    completed. Exposed for tests. */
std::string json5ToJson(std::string_view text);

/*! Finds the bodies of every metadata block in a source, in order. */
std::vector<std::string> kernelMetadataBlocks(std::string_view source);

OFXGRIP_NAMESPACE_END
