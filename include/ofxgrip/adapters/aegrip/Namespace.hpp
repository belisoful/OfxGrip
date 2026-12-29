// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Namespace.hpp
	@brief The namespace of the AEGrip adapter, `ofxgrip::aegrip`.

	Introduced in OfxGrip 0.5.0. The adapter declares and renders an effect the way AEGrip does, on
	OpenFX hosts. Its model is AEGrip's native API at commit `9a20a24`. It includes no file of AEGrip or
	of Adobe.

	Several names exist in both `ofxgrip` and `ofxgrip::aegrip`, such as `RenderFrame`. An effect says
	`using namespace ofxgrip::aegrip` alone. That namespace also holds the names of the tools an effect
	uses: the ones below, and in each header the ones that header works with.
*/
#pragma once

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Overlay.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

/*! Opens and closes `ofxgrip::aegrip`. */
#define OFXGRIP_AEGRIP_NAMESPACE_BEGIN OFXGRIP_NAMESPACE_BEGIN namespace aegrip {
#define OFXGRIP_AEGRIP_NAMESPACE_END } OFXGRIP_NAMESPACE_END

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::BitDepth;
using ofxgrip::Bytes;
using ofxgrip::ByteReader;
using ofxgrip::ByteWriter;
using ofxgrip::DrawKit;
using ofxgrip::Error;
using ofxgrip::ErrorCode;
using ofxgrip::Field;
using ofxgrip::GpuApi;
using ofxgrip::kParameterIdNone;
using ofxgrip::kParameterIdRoot;
using ofxgrip::OfxGripException;
using ofxgrip::OverlayColor;
using ofxgrip::OverlayColorRole;
using ofxgrip::OverlayGeometry;
using ofxgrip::OverlayModifier;
using ofxgrip::OverlayModifiers;
using ofxgrip::OverlayPart;
using ofxgrip::OverlayStipple;
using ofxgrip::OverlayTextAlign;
using ofxgrip::ParameterId;
using ofxgrip::PathData;
using ofxgrip::Point2D;
using ofxgrip::Point3D;
using ofxgrip::PointHandlePart;
using ofxgrip::Rational;
using ofxgrip::RectD;
using ofxgrip::RectI;
using ofxgrip::Result;
using ofxgrip::RGB;
using ofxgrip::RGBA;
using ofxgrip::Time;
using ofxgrip::Value;

OFXGRIP_AEGRIP_NAMESPACE_END
