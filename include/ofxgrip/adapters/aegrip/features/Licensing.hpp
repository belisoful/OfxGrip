// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Licensing.hpp
	@brief The license of a product: its status, its menu, and the mark on an unlicensed output.

	Introduced in OfxGrip 0.5.0. Each applied effect gets OfxGrip's `Licensing` component. The component asks
	the store, offers the menu `ofxgrip_licensing`, marks an unlicensed frame, and keeps the last entitlement
	with the project. This feature is the process's view of those components.

	A frame keeps the status it was rendered under. OpenFX gives an effect no part in the host's cache key.
	The component writes its hidden toggle when the status changes, which tells the host.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/ofx/features/Licensing.hpp>

#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::LicensedProduct;
using ofxgrip::LicensingSpec;

/*! The feature. */
class Licensing final : public EffectFeature {
public:
	/*! Without a provider, the registry creates the one the spec names. */
	Licensing(LicensingSpec spec, LicensedProduct product, std::shared_ptr<LicensingProvider> provider = nullptr);
	/*! AEGrip's form. `paths` gives a provider that keeps files, and has no folder yet, the support folder.
	    `configurationProblems` reads the bundle that the host names, so `plugin` is not used. */
	Licensing(LicensingSpec spec, LicensedProduct product, const std::shared_ptr<PathService>& paths, std::shared_ptr<LicensingProvider> provider = nullptr, const std::filesystem::path& plugin = {});
	~Licensing() override;

	/*! How long an answer holds that ends with time alone: a trial, an offline grace period, or a license
	    with an end. Set it in `setup`. */
	std::chrono::steady_clock::duration recheck{std::chrono::minutes(1)};

	void setup(EffectDescriptor& descriptor) override;
	Error preRender(PreRender& pre) const override;

	const LicensingSpec& spec() const noexcept { return model_.spec(); }
	LicensingProvider* provider() const noexcept { return model_.provider(); }

	/*! The status, the entitlement, and whether the holder has a license for an earlier version only. They
	    are the ones of an applied effect. While the process has none, the status is `Unknown`. Any
	    thread. */
	LicenseStatus status() const;
	bool isLicensed() const { return ofxgrip::licenseStatusUnlocks(status()); }
	bool upgradeAvailable() const;
	std::optional<LicenseEntitlement> entitlement() const;
	/*! The mark of a frame rendered under a status, or none. Any thread. */
	std::optional<WatermarkConfiguration> watermarkFor(LicenseStatus status) const { return model_.watermarkFor(status); }

	/*! Asks the provider again. Main thread. */
	void refresh() const;
	/*! Forces a status, for the debug menu. `Unknown` ends it. Main thread. */
	void force(LicenseStatus status) const;
	/*! The mistakes in the plug-in's bundle that keep the store from working. Main thread. */
	std::vector<std::string> configurationProblems() const;

	/*! The status a snapshot was made under: `Licensed`, `Trial`, `Unlicensed`, or `Unknown`. A grace period
	    counts as licensed, and an expired license as unlicensed. `Unknown` for an effect without
	    licensing. */
	static LicenseStatus statusOf(const RenderSnapshot& snapshot) noexcept;

private:
	class Follower;
	/*! The components of the applied effects. A component is in the list from its creation to its end. */
	std::vector<ofxgrip::Licensing*> applied() const;

	ofxgrip::Licensing model_;  /*!< Belongs to no applied effect. It holds the provider they share. */
	LicensedProduct product_;
	std::shared_ptr<LicensingProvider> provider_;
	mutable std::mutex mutex_;
	mutable std::vector<ofxgrip::Licensing*> applied_;
	mutable LicenseStatus forced_{LicenseStatus::Unknown};
};

OFXGRIP_AEGRIP_NAMESPACE_END
