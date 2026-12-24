// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Licensing.hpp>

#include <ofxgrip/core/Debug.hpp>
#include <ofxgrip/core/StoreProviders.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// Links the store providers into every program that has the extension. A static library's object is
// linked only when something names it, so the registration cannot start in its own source.
[[maybe_unused]] const bool kStoresRegistered = registerStoreLicensingProviders();

}  // namespace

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

// ---- parameters ---------------------------------------------------------------------------------

ParameterSpec licenseStatusParameter(ParameterId id, std::string key)
{
	ParameterSpec spec = ParameterSpec::boolParam(id, std::move(key), "Product Licensed", false);
	spec.hostFlags = HostFlag::Hidden | HostFlag::NotAnimatable | HostFlag::NoEvaluateOnChange | HostFlag::NoUndo | HostFlag::DontSave;
	spec.appFlags = AppFlag::NoState | AppFlag::PresetNoValue | AppFlag::PresetNoTags | AppFlag::PresetNoMeta;
	return spec;
}

ParameterSpec licensingMenuParameter(const LicensingSpec& spec, const LicensingProvider* provider, ParameterId id, std::string key)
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
	ParameterSpec menu = ParameterSpec::menuParam(id, std::move(key), "Licensing", std::move(options), 0);
	menu.hostFlags = HostFlag::NotAnimatable | HostFlag::NoEvaluateOnChange | HostFlag::NoUndo | HostFlag::DontSave;
	menu.appFlags = AppFlag::NoState | AppFlag::PresetNoValue | AppFlag::PresetNoTags | AppFlag::PresetNoMeta;
	return menu;
}

// ---- extension ----------------------------------------------------------------------------------

namespace {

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

}  // namespace

LicensingExtension::LicensingExtension(std::shared_ptr<LicensingProvider> provider, LicensingSpec spec, ParameterId statusParameter, ParameterId menuParameter, ParameterId debugMenuParameter)
: provider_(std::move(provider)), liveness_(std::make_shared<Liveness>()), spec_(std::move(spec)), statusParameter_(statusParameter), menuParameter_(menuParameter), debugMenuParameter_(debugMenuParameter)
{
	liveness_->extension = this;
}

LicensingExtension::~LicensingExtension()
{
	stopObserving();
	std::lock_guard<std::mutex> lock(liveness_->mutex);
	liveness_->extension = nullptr;
}

void LicensingExtension::stopObserving()
{
	if (provider_ && observation_ != 0) {
		LicensingObservers::shared().unsubscribe(*provider_, productId_, observation_);
		observation_ = 0;
	}
}

std::vector<EventId> LicensingExtension::interests() const
{
	return {EventId::CreateInstance, EventId::InstanceChanged, EventId::BuildSnapshot, EventId::Render, EventId::DestroyInstance};
}

int LicensingExtension::priority(EventId id) const
{
	switch (id) {
	case EventId::CreateInstance: return -16;
	case EventId::InstanceChanged: return -13;  // before the debug menu resets its row
	case EventId::Render: return kPriorityLast;  // the watermark goes on after every other observer
	default: return defaultPriority();
	}
}

bool LicensingExtension::load(EffectHost& host, int index)
{
	if (!Extension::load(host, index)) {
		return false;
	}
	const EffectManifest& manifest = host.manifest();
	productId_ = spec_.productId.empty() ? manifest.identity.uuid : spec_.productId;
	productVersion_ = spec_.productVersion.empty() ? manifest.version.toString() : spec_.productVersion;
	if (spec_.licensedVersion == "*") {
		licensedMajor_ = manifest.version.major;
	} else if (!spec_.licensedVersion.empty()) {
		Version v;
		if (Version::parse(spec_.licensedVersion, v)) {
			licensedMajor_ = v.major;
		}
	}
	if (!spec_.releaseDate.empty() && !parseIso8601(spec_.releaseDate, releaseDate_)) {
		host.services().log().warning("The licensing release date does not parse: " + spec_.releaseDate);
	}
	return true;
}

void LicensingExtension::handle(Event& event)
{
	switch (event.id) {
	case EventId::CreateInstance: {
		// The cached entitlement from the document answers before the provider does.
		Bytes stored;
		if (host()->services().persistence().load(kPersistenceKey, stored).ok()) {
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
				if (liveness->extension != nullptr) {
					liveness->extension->applyStatus(status, true);
				}
			});
		}
		break;
	}
	case EventId::InstanceChanged: {
		const auto& change = static_cast<const ChangeEvent&>(event);
		ParameterService& params = host()->services().parameters();
		if (change.parameter == statusParameter_ && change.reason == ChangeReason::UserEdited) {
			// An edit to the toggle is reverted to the true status.
			writeToggle();
		} else if (change.parameter == menuParameter_ && change.reason != ChangeReason::PluginEdited) {
			Value current;
			if (params.getCurrent(menuParameter_, current).ok()) {
				const ParameterSpec* spec = params.spec(menuParameter_);
				const int index = current.toInt(0);
				if (spec != nullptr && index > 0) {
					activate(spec->optionKey(index));
					params.setCurrent(menuParameter_, Value(0));
				}
			}
		} else if (debugMenuParameter_ != kParameterIdNone && change.parameter == debugMenuParameter_ && change.reason != ChangeReason::PluginEdited) {
			Value current;
			const ParameterSpec* spec = params.spec(debugMenuParameter_);
			if (spec != nullptr && params.getCurrent(debugMenuParameter_, current).ok()) {
				const std::string_view row = spec->optionKey(current.toInt(0));
				if (row == kDebugMenuKeyLicenseLicensed) {
					setDebugStatus(LicenseStatus::Licensed);
				} else if (row == kDebugMenuKeyLicenseTrial) {
					setDebugStatus(LicenseStatus::Trial);
				} else if (row == kDebugMenuKeyLicenseUnlicensed) {
					setDebugStatus(LicenseStatus::Unlicensed);
				} else if (row == kDebugMenuKeyLicenseClear) {
					setDebugStatus(LicenseStatus::Unknown);
				}
			}
		}
		break;
	}
	case EventId::BuildSnapshot: {
		auto& snapshot = static_cast<SnapshotEvent&>(event);
		std::lock_guard<std::mutex> lock(mutex_);
		snapshot.builder.setLicense(licenseStateFor(status_));
		if (entitlement_) {
			snapshot.builder.setExtra(std::string(kSnapshotKey), entitlement_->encode());
		}
		break;
	}
	case EventId::DestroyInstance:
		stopObserving();
		break;
	default:
		break;
	}
}

LicenseStatus LicensingExtension::gatedStatus(LicenseStatus raw) const
{
	LicenseStatus status = raw;
	// A perpetual license covers the releases inside its update window; a build released after
	// the window closed reads Expired.
	if (releaseDate_ != 0 && entitlement_ && entitlement_->updatesUntil != 0 && licenseStatusUnlocks(status) && entitlement_->kind == LicenseKind::Perpetual && releaseDate_ > entitlement_->updatesUntil) {
		status = LicenseStatus::Expired;
	}
	return status;
}

void LicensingExtension::applyStatus(LicenseStatus raw, bool fromProvider)
{
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		raw_ = raw;
		if (provider_ && provider_->has(LicensingCapability::Entitlement)) {
			entitlement_ = provider_->entitlement(productId_);
		}
		upgrade_ = provider_ && provider_->has(LicensingCapability::VersionGating) && provider_->upgradeAvailable(productId_);
		LicenseStatus gated = gatedStatus(raw);
		if (gated == LicenseStatus::Expired && raw != LicenseStatus::Expired) {
			upgrade_ = true;
		}
		if (debugOverride_) {
			gated = *debugOverride_;
		}
		changed = gated != status_;
		status_ = gated;
	}
	if (changed) {
		++changes_;
		HostServices& services = host()->services();
		if (entitlement_) {
			services.persistence().store(kPersistenceKey, entitlement_->encode());
		}
		writeToggle();
		services.log().info(std::string("License status: ") + std::string(toString(status_)) + (fromProvider ? " (provider)" : ""));
	}
}

void LicensingExtension::writeToggle()
{
	if (host() == nullptr) {
		return;
	}
	ParameterService& params = host()->services().parameters();
	if (params.spec(statusParameter_) == nullptr) {
		return;
	}
	const bool licensed = isLicensed();
	Value current;
	if (params.getCurrent(statusParameter_, current).ok() && current.toBool(false) == licensed) {
		return;
	}
	if (params.canWrite()) {
		params.setCurrent(statusParameter_, Value(licensed));
	} else {
		EditScope scope(host()->services(), "Licensing", false);
		params.setCurrent(statusParameter_, Value(licensed));
	}
}

void LicensingExtension::refresh()
{
	LicenseStatus raw = LicenseStatus::Unknown;
	if (provider_) {
		raw = licensedMajor_ != 0 && provider_->has(LicensingCapability::VersionGating) ? provider_->statusForVersion(productId_, licensedMajor_) : provider_->status(productId_);
	}
	applyStatus(raw, false);
}

LicenseStatus LicensingExtension::status() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return status_;
}

bool LicensingExtension::upgradeAvailable() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return upgrade_;
}

std::optional<LicenseEntitlement> LicensingExtension::entitlement() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return entitlement_;
}

std::optional<WatermarkConfiguration> LicensingExtension::watermarkFor(LicenseStatus status) const
{
	const std::string name = host() != nullptr ? host()->manifest().identity.name : std::string("Unlicensed");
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

std::optional<WatermarkConfiguration> LicensingExtension::watermarkFor(LicenseState state) const
{
	switch (state) {
	case LicenseState::Licensed: return std::nullopt;
	case LicenseState::Trial: return watermarkFor(LicenseStatus::Trial);
	default: return watermarkFor(LicenseStatus::Unlicensed);
	}
}

void LicensingExtension::setDebugStatus(LicenseStatus status)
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

bool LicensingExtension::buy()
{
	return provider_ && provider_->has(LicensingCapability::Buy) && provider_->buy(productId_);
}

bool LicensingExtension::showProduct()
{
	return provider_ && provider_->has(LicensingCapability::ShowProduct) && provider_->showProduct(productId_);
}

bool LicensingExtension::showLicenseEntry()
{
	return provider_ && provider_->has(LicensingCapability::LicenseEntry) && provider_->showLicenseEntry(productId_);
}

void LicensingExtension::deactivate()
{
	if (!provider_ || !provider_->has(LicensingCapability::Deactivation)) {
		return;
	}
	provider_->deactivateLicense(productId_, [this](LicenseStatus status, const Error& e) {
		if (e && host() != nullptr) {
			host()->services().log().warning("Deactivation failed: " + e.describe());
		}
		applyStatus(status, true);
	});
}

void LicensingExtension::checkForUpdates(bool force)
{
	checkForUpdates(force, [liveness = liveness_](const LicenseUpdateInfo& info) {
		std::lock_guard<std::mutex> lock(liveness->mutex);
		LicensingExtension* self = liveness->extension;
		if (self == nullptr || self->host() == nullptr) {
			return;
		}
		if (info.error) {
			self->host()->services().log().warning("Update check failed: " + info.error.describe());
		} else if (info.newVersionFound) {
			self->host()->services().feedback().message(MessageKind::Message, "ofxgrip.licensing.update", "A newer version is available" + (info.product && !info.product->latestVersion.empty() ? ": " + info.product->latestVersion : std::string()));
		}
	});
}

void LicensingExtension::checkForUpdates(bool force, LicenseUpdateInfoHandler handler)
{
	if (!provider_ || !provider_->has(LicensingCapability::UpdateChecking) || !handler) {
		return;
	}
	provider_->checkForUpdates(productId_, productVersion_, force, [liveness = liveness_, handler = std::move(handler)](const LicenseUpdateInfo& info) {
		{
			std::lock_guard<std::mutex> lock(liveness->mutex);
			if (liveness->extension == nullptr) {
				return;
			}
		}
		handler(info);
	});
}

bool LicensingExtension::showSupportForm(std::string_view subject, std::string_view message)
{
	return provider_ && provider_->has(LicensingCapability::Support) && provider_->showSupportForm(subject, message);
}

void LicensingExtension::fetchProductInfo(LicenseProductInfoHandler handler)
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
			if (liveness->extension == nullptr) {
				return;
			}
		}
		handler(info, error);
	});
}

bool LicensingExtension::updateCheckingEnabled() const
{
	return provider_ && provider_->has(LicensingCapability::UpdateChecking) && provider_->updateCheckingEnabled(productId_);
}

void LicensingExtension::setUpdateCheckingEnabled(bool enabled)
{
	if (provider_ && provider_->has(LicensingCapability::UpdateChecking)) {
		provider_->setUpdateCheckingEnabled(productId_, enabled);
	}
}

std::vector<std::string> LicensingExtension::hostConfigurationProblems() const
{
	if (!provider_ || host() == nullptr) {
		return {};
	}
	return provider_->hostConfigurationProblems(host()->services().identity().bundlePath);
}

void LicensingExtension::activate(std::string_view rowKey)
{
	HostServices& services = host()->services();
	auto report = [&services](bool taken, std::string_view what) {
		if (!taken) {
			services.feedback().message(MessageKind::Message, "ofxgrip.licensing", "The store cannot " + std::string(what) + " from here");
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
		services.feedback().message(MessageKind::Message, "ofxgrip.licensing", "License status: " + std::string(toString(status())));
	}
}

OFXGRIP_NAMESPACE_END
