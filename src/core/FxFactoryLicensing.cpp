// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FxFactoryLicensing.hpp>
#include <ofxgrip/core/PathText.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>

OFXGRIP_NAMESPACE_BEGIN

#if defined(__APPLE__)
// Defined by the Mac platform module (src/mac/FxFactoryRuntime.mm). Null when FxFactory is not
// installed.
std::shared_ptr<FxFactoryRuntime> makeMacFxFactoryRuntime();
#endif

namespace {

/*! The runtime where FxFactory is absent. */
class AbsentFxFactoryRuntime final : public FxFactoryRuntime {
public:
	bool installed() const override { return false; }
	FxFactoryVersion version() const override { return {}; }
	unsigned licensingStatus(std::string_view) override { return 0; }
	std::optional<unsigned> licensingStatus(std::string_view, FxFactoryVersion) override { return std::nullopt; }
	bool licenseIsUpgradable(std::string_view) override { return false; }
	void productInfo(std::string_view, std::function<void(const std::optional<FxFactoryProductInfo>&, const std::string&)> handler) override { handler(std::nullopt, {}); }
	bool observeStatus(std::string_view, std::function<void(unsigned)>) override { return false; }
	void stopObservingStatus(std::string_view) override {}
	void showProductUpdates(std::string_view, std::string_view, bool, std::function<void(const FxFactoryUpdateResponse&)>) override {}
	bool updateCheckingEnabled(std::string_view) override { return false; }
	void setUpdateCheckingEnabled(std::string_view, bool) override {}
	bool performLicensingAction(unsigned, std::string_view) override { return false; }
	bool contactFormAvailable() const override { return false; }
	bool showContactForm(std::string_view, std::string_view, std::string_view) override { return false; }
};

bool endsWith(std::string_view text, std::string_view suffix)
{
	return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

bool arrayContains(const PlistArray& array, std::string_view value)
{
	return std::any_of(array.begin(), array.end(), [value](const PlistValue& item) { return item.is<std::string>() && item.as<std::string>() == value; });
}

}  // namespace

std::string FxFactoryVersion::toString() const
{
	return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
}

std::shared_ptr<FxFactoryRuntime> systemFxFactoryRuntime()
{
	// Never destroyed: the runtime's observations end through FxFactory, which a static
	// destructor must not call while the binary unloads.
	static auto* runtime = new std::shared_ptr<FxFactoryRuntime>([]() -> std::shared_ptr<FxFactoryRuntime> {
#if defined(__APPLE__)
		if (std::shared_ptr<FxFactoryRuntime> mac = makeMacFxFactoryRuntime()) {
			return mac;
		}
#endif
		return std::make_shared<AbsentFxFactoryRuntime>();
	}());
	return *runtime;
}

FxFactoryLicensingProvider::FxFactoryLicensingProvider(std::shared_ptr<FxFactoryRuntime> runtime)
: runtime_(runtime ? std::move(runtime) : std::make_shared<AbsentFxFactoryRuntime>())
{
}

bool FxFactoryLicensingProvider::available() const
{
	return runtime_->installed();
}

LicenseStatus FxFactoryLicensingProvider::statusFromFxFactory(unsigned status) noexcept
{
	return status <= kFxFactoryStatusLicensed ? static_cast<LicenseStatus>(status) : LicenseStatus::Unknown;
}

LicenseStatus FxFactoryLicensingProvider::status(std::string_view productId)
{
	return statusFromFxFactory(runtime_->licensingStatus(productId));
}

LicenseStatus FxFactoryLicensingProvider::statusForVersion(std::string_view productId, unsigned major)
{
	if (const std::optional<unsigned> status = runtime_->licensingStatus(productId, FxFactoryVersion{major, 0, 0})) {
		return statusFromFxFactory(*status);
	}
	return status(productId);
}

bool FxFactoryLicensingProvider::upgradeAvailable(std::string_view productId)
{
	return runtime_->licenseIsUpgradable(productId);
}

void FxFactoryLicensingProvider::startObserving(std::string_view productId, LicenseStatusHandler handler)
{
	if (!handler) {
		stopObserving(productId);
		return;
	}
	runtime_->observeStatus(productId, [handler = std::move(handler)](unsigned status) { handler(statusFromFxFactory(status)); });
}

void FxFactoryLicensingProvider::stopObserving(std::string_view productId)
{
	runtime_->stopObservingStatus(productId);
}

std::uint32_t FxFactoryLicensingProvider::capabilities() const
{
	std::uint32_t caps = LicensingCapability::Entitlement | LicensingCapability::VersionGating | LicensingCapability::ProductInfo | LicensingCapability::Buy | LicensingCapability::ShowProduct | LicensingCapability::UpdateChecking;
	if (runtime_->contactFormAvailable()) {
		caps = caps | LicensingCapability::Support;
	}
	return caps;
}

std::optional<LicenseEntitlement> FxFactoryLicensingProvider::entitlement(std::string_view productId)
{
	const LicenseStatus current = status(productId);
	if (current != LicenseStatus::Licensed) {
		return std::nullopt;
	}
	LicenseEntitlement e;
	e.productId = std::string(productId);
	e.providerName = name();
	e.status = current;
	return e;
}

LicenseProductInfo FxFactoryLicensingProvider::productInfoFrom(const FxFactoryProductInfo& info)
{
	LicenseProductInfo out;
	out.productName = info.name;
	out.latestVersion = info.latestVersion;
	out.requiredOsVersion = info.latestVersionRequiredOsVersion;
	out.requiredStoreVersion = info.latestVersionRequiredFxFactoryVersion;
	out.discontinued = info.discontinued;
	out.priceUsd = info.priceUsd.value_or(0.0);
	return out;
}

LicenseUpdateInfo FxFactoryLicensingProvider::updateInfoFrom(const FxFactoryUpdateResponse& response)
{
	LicenseUpdateInfo out;
	out.newVersionFound = response.newVersionFound;
	out.postponed = response.postponed;
	if (!response.error.empty()) {
		out.error = Error::make(ErrorCode::Failed, "The update check failed", response.error);
	}
	if (response.product) {
		out.product = productInfoFrom(*response.product);
	}
	return out;
}

void FxFactoryLicensingProvider::fetchProductInfo(std::string_view productId, LicenseProductInfoHandler handler)
{
	if (!handler) {
		return;
	}
	runtime_->productInfo(productId, [handler = std::move(handler)](const std::optional<FxFactoryProductInfo>& info, const std::string& error) {
		const Error failure = error.empty() ? Error::none() : Error::make(ErrorCode::Failed, "FxFactory reports no product information", error);
		handler(info ? std::optional<LicenseProductInfo>(productInfoFrom(*info)) : std::nullopt, failure);
	});
}

bool FxFactoryLicensingProvider::buy(std::string_view productId)
{
	// FxFactory recommends combining Buy with Show.
	return runtime_->performLicensingAction(kFxFactoryActionShow | kFxFactoryActionBuy, productId);
}

bool FxFactoryLicensingProvider::showProduct(std::string_view productId)
{
	return runtime_->performLicensingAction(kFxFactoryActionShow, productId);
}

bool FxFactoryLicensingProvider::updateCheckingEnabled(std::string_view productId)
{
	return runtime_->updateCheckingEnabled(productId);
}

void FxFactoryLicensingProvider::setUpdateCheckingEnabled(std::string_view productId, bool enabled)
{
	runtime_->setUpdateCheckingEnabled(productId, enabled);
}

void FxFactoryLicensingProvider::checkForUpdates(std::string_view productId, std::string_view version, bool force, LicenseUpdateInfoHandler handler)
{
	runtime_->showProductUpdates(productId, version, force, [handler = std::move(handler)](const FxFactoryUpdateResponse& response) {
		if (handler) {
			handler(updateInfoFrom(response));
		}
	});
}

bool FxFactoryLicensingProvider::showSupportForm(std::string_view subject, std::string_view message)
{
	return showContactForm({}, subject, message);
}

bool FxFactoryLicensingProvider::showContactForm(std::string_view recipient, std::string_view subject, std::string_view message)
{
	if (!runtime_->contactFormAvailable()) {
		return false;
	}
	// FxFactory's contact form sends only to its own domain.
	if (!recipient.empty() && !endsWith(recipient, "@fxfactory.com")) {
		return false;
	}
	return runtime_->showContactForm(recipient, subject, message);
}

FxFactoryVersion FxFactoryLicensingProvider::fxFactoryVersion() const
{
	return runtime_->version();
}

std::vector<std::string> FxFactoryLicensingProvider::configurationProblems(const PlistValue& info)
{
	std::vector<std::string> problems;
	const PlistValue* policy = info.get("NSUpdateSecurityPolicy");
	if (policy == nullptr) {
		problems.emplace_back("Info.plist must have property 'NSUpdateSecurityPolicy'");
		return problems;
	}
	if (!policy->is<PlistDict>()) {
		problems.emplace_back("Info.plist property 'NSUpdateSecurityPolicy' must be a Dictionary");
		return problems;
	}
	const std::string package(kFxFactoryPackageId);
	const PlistValue* packages = policy->get("AllowPackages");
	if (packages == nullptr) {
		problems.emplace_back("Info.plist property 'NSUpdateSecurityPolicy' does not have dictionary key 'AllowPackages' for software updating");
	} else if (!packages->is<PlistArray>()) {
		problems.emplace_back("Info.plist property 'NSUpdateSecurityPolicy' key 'AllowPackages' must be an array");
	} else if (!arrayContains(packages->as<PlistArray>(), package)) {
		problems.push_back("Info.plist property 'NSUpdateSecurityPolicy' key 'AllowPackages' array does not contain value '" + package + "'");
	}
	const PlistValue* processes = policy->get("AllowProcesses");
	if (processes == nullptr) {
		problems.emplace_back("Info.plist property 'NSUpdateSecurityPolicy' does not have dictionary key 'AllowProcesses' for software updating");
		return problems;
	}
	if (!processes->is<PlistDict>()) {
		problems.emplace_back("Info.plist property 'NSUpdateSecurityPolicy' key 'AllowProcesses' must be a dictionary for software updating");
		return problems;
	}
	const PlistValue* names = processes->get(package);
	if (names == nullptr) {
		problems.push_back("Info.plist property 'NSUpdateSecurityPolicy' key 'AllowProcesses' must have key '" + package + "' for software updating");
	} else if (!names->is<PlistArray>()) {
		problems.push_back("Info.plist property 'NSUpdateSecurityPolicy' key 'AllowProcesses' key '" + package + "' is not an Array for software updating");
	} else {
		for (std::string_view process : {kFxFactoryBundleProcess, kFxFactoryBundleProcessHelper}) {
			if (!arrayContains(names->as<PlistArray>(), process)) {
				problems.push_back("Info.plist property 'NSUpdateSecurityPolicy' key 'AllowProcesses' key '" + package + "' array does not contain value '" + std::string(process) + "'");
			}
		}
	}
	return problems;
}

std::vector<std::string> FxFactoryLicensingProvider::hostConfigurationProblems(const std::filesystem::path& bundle)
{
	const std::filesystem::path plist = bundle / "Contents" / "Info.plist";
	std::ifstream in(plist, std::ios::binary);
	if (!in) {
		return {"The bundle has no readable Info.plist at " + pathText(plist)};
	}
	std::ostringstream text;
	text << in.rdbuf();
	PlistValue info;
	if (Error error = parsePlist(text.str(), info); error) {
		return {"The bundle's Info.plist does not parse: " + error.describe()};
	}
	return configurationProblems(info);
}

OFXGRIP_NAMESPACE_END
