// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/Licensing.hpp>

#include "Menu.hpp"

#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/StoreProviders.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/features/Debug.hpp>

#include <algorithm>
#include <map>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// Links the store providers into every program that has the feature. A static library's object is
// linked only when something names it, so the registration cannot start in its own source.
[[maybe_unused]] const bool kStoresRegistered = registerStoreLicensingProviders();

/*! Fans one provider's status reports out to every instance observing a product. The instances
    of a plug-in share their factory's provider, and a provider keeps one observer per product,
    so the first subscriber starts the provider's observation and the last one stops it. */
class LicensingObservers {
public:
	static LicensingObservers& shared()
	{
		// Never destroyed: a provider's thread may report while the binary unloads.
		static auto* observers = new LicensingObservers();
		return *observers;
	}

	std::uint64_t subscribe(LicensingProvider& provider, const std::string& productId, LicenseStatusHandler handler)
	{
		std::lock_guard<std::mutex> control(control_);
		const Key key{&provider, productId};
		bool first = false;
		std::uint64_t token = 0;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			token = ++next_;
			auto& handlers = subscribers_[key];
			first = handlers.empty();
			handlers.emplace(token, std::move(handler));
		}
		if (first) {
			// Outside the data lock: a provider may report the current status at once.
			provider.startObserving(productId, [key](LicenseStatus status) { shared().deliver(key, status); });
		}
		return token;
	}

	void unsubscribe(LicensingProvider& provider, const std::string& productId, std::uint64_t token)
	{
		std::lock_guard<std::mutex> control(control_);
		const Key key{&provider, productId};
		bool last = false;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			auto found = subscribers_.find(key);
			if (found == subscribers_.end() || found->second.erase(token) == 0) {
				return;
			}
			last = found->second.empty();
			if (last) {
				subscribers_.erase(found);
			}
		}
		if (last) {
			provider.stopObserving(productId);
		}
	}

private:
	using Key = std::pair<const LicensingProvider*, std::string>;

	void deliver(const Key& key, LicenseStatus status)
	{
		std::vector<LicenseStatusHandler> handlers;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			auto found = subscribers_.find(key);
			if (found == subscribers_.end()) {
				return;
			}
			for (const auto& [token, handler] : found->second) {
				handlers.push_back(handler);
			}
		}
		for (const LicenseStatusHandler& handler : handlers) {
			handler(status);
		}
	}

	std::mutex control_;
	std::mutex mutex_;
	std::uint64_t next_{0};
	std::map<Key, std::map<std::uint64_t, LicenseStatusHandler>> subscribers_;
};

/*! The provider the instances with the same declaration share. It lives while one of them uses it. */
std::shared_ptr<LicensingProvider> sharedProvider(const LicensingSpec& spec)
{
	struct Entry {
		std::string name;
		LicensingSettings settings;
		std::weak_ptr<LicensingProvider> provider;
	};
	// Never destroyed: a provider's thread may hold the last reference while the binary unloads.
	static auto* mutex = new std::mutex();
	static auto* entries = new std::vector<Entry>();
	std::lock_guard<std::mutex> lock(*mutex);
	std::erase_if(*entries, [](const Entry& entry) { return entry.provider.expired(); });
	for (const Entry& entry : *entries) {
		if (entry.name == spec.provider && entry.settings == spec.settings) {
			if (std::shared_ptr<LicensingProvider> provider = entry.provider.lock()) {
				return provider;
			}
		}
	}
	std::shared_ptr<LicensingProvider> provider = createLicensingProvider(spec);
	if (provider) {
		entries->push_back({spec.provider, spec.settings, provider});
	}
	return provider;
}

/*! Gives a provider that keeps files the support folder, where its settings name none. */
void supplyDirectory(LicensingProvider* provider, const std::filesystem::path& directory)
{
	if (auto* trial = dynamic_cast<TrialLicensingProvider*>(provider); trial != nullptr && trial->directory().empty()) {
		trial->setDirectory(directory);
	}
	if (auto* file = dynamic_cast<FileLicensingProvider*>(provider); file != nullptr && file->directory().empty()) {
		file->setDirectory(directory);
	}
}

/*! The status a row of the debug menu forces. `Unknown` clears the override. */
std::optional<LicenseStatus> forcedStatus(int index)
{
	static const std::map<std::string_view, LicenseStatus> forced{
		{kDebugMenuKeyLicenseLicensed, LicenseStatus::Licensed},
		{kDebugMenuKeyLicenseTrial, LicenseStatus::Trial},
		{kDebugMenuKeyLicenseUnlicensed, LicenseStatus::Unlicensed},
		{kDebugMenuKeyLicenseClear, LicenseStatus::Unknown},
	};
	const std::vector<ChoiceOption> rows = Debug::rows(true);
	if (index < 0 || static_cast<std::size_t>(index) >= rows.size()) {
		return std::nullopt;
	}
	const auto found = forced.find(rows[static_cast<std::size_t>(index)].key);
	return found == forced.end() ? std::nullopt : std::optional<LicenseStatus>(found->second);
}

}  // namespace

std::shared_ptr<LicensingProvider> createLicensingProvider(const LicensingSpec& spec)
{
	std::shared_ptr<LicensingProvider> provider = LicensingProviders::create(spec.provider, spec.settings);
	if (auto* file = dynamic_cast<FileLicensingProvider*>(provider.get())) {
		file->setReveal(revealInFileBrowser);
	}
	return provider;
}

LicenseState licenseStateFor(LicenseStatus status) noexcept
{
	switch (status) {
	case LicenseStatus::Licensed:
	case LicenseStatus::OfflineGrace:
		return LicenseState::Licensed;
	case LicenseStatus::Trial:
		return LicenseState::Trial;
	case LicenseStatus::Unknown:
		return LicenseState::Unknown;
	default:
		return LicenseState::Unlicensed;
	}
}

std::vector<ChoiceOption> Licensing::rows(const LicensingSpec& spec, const LicensingProvider* provider)
{
	std::vector<ChoiceOption> options;
	options.push_back({std::string(kLicensingMenuKeyStatus), "Licensing"});
	if (provider != nullptr) {
		if (spec.showBuyButton && provider->has(LicensingCapability::Buy)) {
			options.push_back({std::string(kLicensingMenuKeyBuy), "Buy..."});
		}
		if (spec.showProductButton && provider->has(LicensingCapability::ShowProduct)) {
			options.push_back({std::string(kLicensingMenuKeyShowProduct), "Show Product..."});
		}
		if (provider->has(LicensingCapability::LicenseEntry)) {
			options.push_back({std::string(kLicensingMenuKeyEnterLicense), "Enter License..."});
		}
		if (provider->has(LicensingCapability::Deactivation)) {
			options.push_back({std::string(kLicensingMenuKeyDeactivate), "Deactivate This Machine"});
		}
		if (spec.autoChecking && provider->has(LicensingCapability::UpdateChecking)) {
			options.push_back({std::string(kLicensingMenuKeyCheckUpdates), "Check for Updates"});
		}
	}
	options.push_back({std::string(kLicensingMenuKeyRefresh), "Refresh License Status"});
	return options;
}

Licensing::Licensing(LicensingSpec spec, LicensedProduct product, std::shared_ptr<LicensingProvider> provider)
    : spec_(std::move(spec)), product_(std::move(product)), provider_(provider ? std::move(provider) : sharedProvider(spec_)), liveness_(std::make_shared<Liveness>())
{
	rows_ = rows(spec_, provider_.get());
	productId_ = spec_.productId.empty() ? product_.id : spec_.productId;
	productVersion_ = spec_.productVersion.empty() ? product_.version.toString() : spec_.productVersion;
	if (spec_.licensedVersion == "*") {
		licensedMajor_ = product_.version.major;
	} else if (Version v; !spec_.licensedVersion.empty() && Version::parse(spec_.licensedVersion, v)) {
		licensedMajor_ = v.major;
	}
}

Licensing::~Licensing()
{
	stopObserving();
}

void Licensing::stopObserving()
{
	if (provider_ && observation_ != 0) {
		LicensingObservers::shared().unsubscribe(*provider_, productId_, observation_);
		observation_ = 0;
	}
}

void Licensing::describe(ContextDescriptor& context)
{
	FrameworkParams::addBoolean(context.params(), kStatusParamName).label("Product Licensed").defaultValue(false).secret().animates(false).evaluateOnChange(false).canUndo(false).persistent(false);
	declareMenu(context, kMenuParamName, "Licensing", rows_);
}

Error Licensing::created(ImageEffect& effect)
{
	effect_ = &effect;
	liveness_->feature = this;
	HostInstance& host = effect.host();
	if (!provider_) {
		host.log().warning("No licensing provider is registered under " + spec_.provider);
	}
	if (!spec_.releaseDate.empty() && !parseIso8601(spec_.releaseDate, releaseDate_)) {
		host.log().warning("The licensing release date does not parse: " + spec_.releaseDate);
	}
	supplyDirectory(provider_.get(), host.paths().userSupportDirectory());
	// The cached entitlement from the document answers before the provider does.
	Bytes stored;
	if (host.state().load(kPersistenceKey, stored).ok()) {
		LicenseEntitlement e;
		if (LicenseEntitlement::decode(stored, e).ok()) {
			std::lock_guard<std::mutex> lock(mutex_);
			entitlement_ = e;
		}
	}
	refresh();
	if (provider_ && observation_ == 0) {
		observation_ = LicensingObservers::shared().subscribe(*provider_, productId_, [liveness = liveness_](LicenseStatus status) {
			std::lock_guard<std::mutex> lock(liveness->mutex);
			if (liveness->feature != nullptr) {
				liveness->feature->applyStatus(status, true);
			}
		});
	}
	return Error::none();
}

void Licensing::destroyed(ImageEffect&) noexcept
{
	stopObserving();
	{
		std::lock_guard<std::mutex> lock(liveness_->mutex);
		liveness_->feature = nullptr;
	}
	effect_ = nullptr;
}

Error Licensing::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	showStatus();
	if (change.isClip) {
		return Error::none();
	}
	if (change.name == kStatusParamName && change.reason == ChangeReason::UserEdited) {
		// An edit to the toggle is reverted to the true status.
		writeToggle();
	} else if (change.name == kMenuParamName) {
		runPickedRow(effect, change, kMenuParamName, [this](std::size_t row) {
			if (row < rows_.size()) {
				activate(rows_[row].key);
			}
		});
	} else if (change.name == Debug::kParamName && change.reason != ChangeReason::PluginEdited) {
		Value picked;
		if (InstanceActions::paramAccess(effect).read(Debug::kParamName, std::nullopt, picked).ok()) {
			if (const std::optional<LicenseStatus> forced = forcedStatus(picked.toInt(0))) {
				setDebugStatus(*forced);
			}
		}
	}
	return Error::none();
}

Error Licensing::flush(ImageEffect&)
{
	showStatus();
	return Error::none();
}

void Licensing::buildSnapshot(ImageEffect&, RenderSnapshotBuilder& builder)
{
	recheckLapse();
	std::lock_guard<std::mutex> lock(mutex_);
	builder.setLicense(licenseStateFor(status_));
	if (entitlement_) {
		builder.setExtra(std::string(kSnapshotKey), entitlement_->encode());
	}
}

std::optional<WatermarkConfiguration> Licensing::watermark(ImageEffect&, const RenderSnapshot& snapshot)
{
	return watermarkFor(snapshot.license());
}

LicenseStatus Licensing::gatedStatus(LicenseStatus raw) const
{
	LicenseStatus status = raw;
	// A perpetual license covers the releases inside its update window; a build released after
	// the window closed reads Expired.
	if (releaseDate_ != 0 && entitlement_ && entitlement_->updatesUntil != 0 && licenseStatusUnlocks(status) && entitlement_->kind == LicenseKind::Perpetual && releaseDate_ > entitlement_->updatesUntil) {
		status = LicenseStatus::Expired;
	}
	return status;
}

bool Licensing::take(LicenseStatus raw, std::optional<unsigned> answersBefore)
{
	const bool gates = provider_ && provider_->has(LicensingCapability::VersionGating);
	// A license for an earlier version does not unlock this one, whoever reports it.
	if (gates && licensedMajor_ != 0 && licenseStatusUnlocks(raw)) {
		raw = provider_->statusForVersion(productId_, licensedMajor_);
	}
	const bool states = provider_ && provider_->has(LicensingCapability::Entitlement);
	std::optional<LicenseEntitlement> entitlement = states ? provider_->entitlement(productId_) : std::nullopt;
	const bool upgrade = gates && provider_->upgradeAvailable(productId_);
	std::lock_guard<std::mutex> lock(mutex_);
	if (answersBefore && *answersBefore != answers_) {
		return false;
	}
	++answers_;
	asked_ = std::chrono::steady_clock::now();
	raw_ = raw;
	if (states) {
		entitlement_ = std::move(entitlement);
	}
	upgrade_ = upgrade;
	LicenseStatus gated = gatedStatus(raw);
	if (gated == LicenseStatus::Expired && raw != LicenseStatus::Expired) {
		upgrade_ = true;
	}
	if (debugOverride_) {
		gated = *debugOverride_;
	}
	const bool changed = gated != status_;
	status_ = gated;
	changes_ += changed ? 1 : 0;
	return changed;
}

void Licensing::recheckLapse()
{
	if (!provider_ || provider_->reportsLapses()) {
		return;
	}
	unsigned answers = 0;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const bool lapses = raw_ == LicenseStatus::Trial || raw_ == LicenseStatus::OfflineGrace || (licenseStatusUnlocks(raw_) && entitlement_ && entitlement_->expiresAt != 0);
		const auto now = std::chrono::steady_clock::now();
		if (!lapses || now - asked_ < recheck) {
			return;
		}
		// One render asks, and the others use the last answer meanwhile.
		asked_ = now;
		answers = answers_;
	}
	if (take(provider_->status(productId_), answers)) {
		std::lock_guard<std::mutex> lock(mutex_);
		unshown_ = true;
	}
}

void Licensing::showStatus()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!std::exchange(unshown_, false)) {
			return;
		}
	}
	saveStatus(true);
}

void Licensing::applyStatus(LicenseStatus raw, bool fromProvider)
{
	if (take(raw)) {
		saveStatus(fromProvider);
	}
}

void Licensing::saveStatus(bool fromProvider)
{
	if (effect_ == nullptr) {
		return;
	}
	HostInstance& host = effect_->host();
	if (const std::optional<LicenseEntitlement> entitlement = this->entitlement()) {
		if (Error e = host.state().store(kPersistenceKey, entitlement->encode())) {
			host.log().warning("The license was not saved with the instance: " + e.describe());
		}
	}
	writeToggle();
	host.log().info("License status: " + std::string(toString(status())) + (fromProvider ? " (provider)" : ""));
}

void Licensing::writeToggle()
{
	if (effect_ == nullptr) {
		return;
	}
	ParamAccess& params = InstanceActions::paramAccess(*effect_);
	if (!params.has(kStatusParamName)) {
		return;
	}
	const bool licensed = isLicensed();
	Value current;
	if (params.read(kStatusParamName, std::nullopt, current).ok() && current.toBool(false) == licensed) {
		return;
	}
	HostInstance& host = effect_->host();
	const bool edit = !host.canWrite();
	if (edit && host.beginEdit("Licensing")) {
		// The toggle follows at the next change of the status.
		return;
	}
	Error e = params.write(kStatusParamName, Value(licensed));
	if (edit) {
		const Error closed = host.endEdit();
		e = e ? e : closed;
	}
	if (e) {
		host.log().warning("The license toggle was not set: " + e.describe());
	}
}

void Licensing::refresh()
{
	applyStatus(provider_ ? provider_->status(productId_) : LicenseStatus::Unknown, false);
}

LicenseStatus Licensing::status() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return status_;
}

bool Licensing::upgradeAvailable() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return upgrade_;
}

std::optional<LicenseEntitlement> Licensing::entitlement() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return entitlement_;
}

std::optional<WatermarkConfiguration> Licensing::watermarkFor(LicenseStatus status) const
{
	const std::string name = product_.name.empty() ? std::string("Unlicensed") : product_.name;
	switch (status) {
	case LicenseStatus::Licensed:
	case LicenseStatus::OfflineGrace:
		return std::nullopt;
	case LicenseStatus::Trial:
		if (!spec_.watermarkTrial) {
			return std::nullopt;
		}
		if (spec_.trialWatermark) {
			WatermarkConfiguration c = *spec_.trialWatermark;
			if (c.text.empty()) {
				c.text = name + " Trial";
			}
			return c;
		}
		return WatermarkConfiguration::trial(name + " Trial");
	default:
		if (!spec_.watermarkUnlicensed) {
			return std::nullopt;
		}
		if (spec_.unlicensedWatermark) {
			WatermarkConfiguration c = *spec_.unlicensedWatermark;
			if (c.text.empty()) {
				c.text = name;
			}
			return c;
		}
		return WatermarkConfiguration::unlicensed(name);
	}
}

std::optional<WatermarkConfiguration> Licensing::watermarkFor(LicenseState state) const
{
	switch (state) {
	case LicenseState::Licensed: return std::nullopt;
	case LicenseState::Trial: return watermarkFor(LicenseStatus::Trial);
	default: return watermarkFor(LicenseStatus::Unlicensed);
	}
}

void Licensing::setDebugStatus(LicenseStatus status)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (status == LicenseStatus::Unknown) {
			debugOverride_.reset();
		} else {
			debugOverride_ = status;
		}
	}
	LicenseStatus raw = LicenseStatus::Unknown;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		raw = raw_;
	}
	applyStatus(raw, false);
}

bool Licensing::buy()
{
	return provider_ && provider_->has(LicensingCapability::Buy) && provider_->buy(productId_);
}

bool Licensing::showProduct()
{
	return provider_ && provider_->has(LicensingCapability::ShowProduct) && provider_->showProduct(productId_);
}

bool Licensing::showLicenseEntry()
{
	return provider_ && provider_->has(LicensingCapability::LicenseEntry) && provider_->showLicenseEntry(productId_);
}

void Licensing::deactivate()
{
	if (!provider_ || !provider_->has(LicensingCapability::Deactivation)) {
		return;
	}
	provider_->deactivateLicense(productId_, [liveness = liveness_](LicenseStatus status, const Error& e) {
		std::lock_guard<std::mutex> lock(liveness->mutex);
		Licensing* self = liveness->feature;
		if (self == nullptr) {
			return;
		}
		if (e) {
			self->effect_->host().log().warning("Deactivation failed: " + e.describe());
		}
		self->applyStatus(status, true);
	});
}

void Licensing::checkForUpdates(bool force)
{
	checkForUpdates(force, [liveness = liveness_](const LicenseUpdateInfo& info) {
		std::lock_guard<std::mutex> lock(liveness->mutex);
		Licensing* self = liveness->feature;
		if (self == nullptr) {
			return;
		}
		HostInstance& host = self->effect_->host();
		if (info.error) {
			host.log().warning("Update check failed: " + info.error.describe());
		} else if (info.newVersionFound) {
			host.feedback().message(MessageKind::Message, "ofxgrip.licensing.update", "A newer version is available" + (info.product && !info.product->latestVersion.empty() ? ": " + info.product->latestVersion : std::string()));
		}
	});
}

void Licensing::checkForUpdates(bool force, LicenseUpdateInfoHandler handler)
{
	if (!provider_ || !provider_->has(LicensingCapability::UpdateChecking) || !handler) {
		return;
	}
	provider_->checkForUpdates(productId_, productVersion_, force, [liveness = liveness_, handler = std::move(handler)](const LicenseUpdateInfo& info) {
		{
			std::lock_guard<std::mutex> lock(liveness->mutex);
			if (liveness->feature == nullptr) {
				return;
			}
		}
		handler(info);
	});
}

bool Licensing::showSupportForm(std::string_view subject, std::string_view message)
{
	return provider_ && provider_->has(LicensingCapability::Support) && provider_->showSupportForm(subject, message);
}

void Licensing::fetchProductInfo(LicenseProductInfoHandler handler)
{
	if (!handler) {
		return;
	}
	if (!provider_ || !provider_->has(LicensingCapability::ProductInfo)) {
		handler(std::nullopt, Error::make(ErrorCode::Unsupported, "The provider fetches no product information"));
		return;
	}
	provider_->fetchProductInfo(productId_, [liveness = liveness_, handler = std::move(handler)](const std::optional<LicenseProductInfo>& info, const Error& error) {
		{
			std::lock_guard<std::mutex> lock(liveness->mutex);
			if (liveness->feature == nullptr) {
				return;
			}
		}
		handler(info, error);
	});
}

bool Licensing::updateCheckingEnabled() const
{
	return provider_ && provider_->has(LicensingCapability::UpdateChecking) && provider_->updateCheckingEnabled(productId_);
}

void Licensing::setUpdateCheckingEnabled(bool enabled)
{
	if (provider_ && provider_->has(LicensingCapability::UpdateChecking)) {
		provider_->setUpdateCheckingEnabled(productId_, enabled);
	}
}

std::vector<std::string> Licensing::hostConfigurationProblems() const
{
	if (!provider_ || effect_ == nullptr) {
		return {};
	}
	return provider_->hostConfigurationProblems(pathFromText(effect_->bundlePath()));
}

void Licensing::activate(std::string_view rowKey)
{
	if (effect_ == nullptr) {
		return;
	}
	FeedbackService& feedback = effect_->host().feedback();
	const auto report = [&feedback](bool taken, std::string_view what) {
		if (!taken) {
			feedback.message(MessageKind::Message, "ofxgrip.licensing", "The store cannot " + std::string(what) + " from here");
		}
	};
	if (rowKey == kLicensingMenuKeyBuy) {
		report(buy(), "buy the product");
	} else if (rowKey == kLicensingMenuKeyShowProduct) {
		report(showProduct(), "show the product");
	} else if (rowKey == kLicensingMenuKeyEnterLicense) {
		report(showLicenseEntry(), "enter a license");
	} else if (rowKey == kLicensingMenuKeyDeactivate) {
		deactivate();
	} else if (rowKey == kLicensingMenuKeyCheckUpdates) {
		checkForUpdates(true);
	} else if (rowKey == kLicensingMenuKeyRefresh) {
		refresh();
		feedback.message(MessageKind::Message, "ofxgrip.licensing", "License status: " + std::string(toString(status())));
	}
}

OFXGRIP_NAMESPACE_END
