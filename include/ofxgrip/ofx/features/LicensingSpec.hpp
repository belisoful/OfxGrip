// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  LicensingSpec.hpp
	@brief The licensing declaration of an effect.

	Introduced in OfxGrip 0.5.0 as a header of its own; the record dates from 0.4.0.
*/
#pragma once

#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Watermark.hpp>

#include <optional>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! How a product is licensed. An empty `provider` declares no licensing. Introduced in OfxGrip
    0.4.0. */
struct LicensingSpec {
	std::string provider;                 /*!< The registry name of the provider. */
	std::string productId;                /*!< Empty means the effect's own identifier. */
	std::string productVersion;           /*!< Empty means the effect's version. */
	std::string licensedVersion;          /*!< The major a license must cover; empty shares one status, `*` means the effect's major. */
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

OFXGRIP_NAMESPACE_END
