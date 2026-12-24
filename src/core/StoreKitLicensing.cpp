// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/StoreKitLicensing.hpp>

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

#if defined(__APPLE__)
#include <pwd.h>
#include <unistd.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

#if defined(__APPLE__)
// Defined by the Mac platform module (src/mac/StoreKitLauncher.mm).
bool openApplicationWithUrl(const std::string& application, const std::string& url, bool activate);
#endif

namespace {

std::string percentEncoded(std::string_view text)
{
	static constexpr char kHex[] = "0123456789ABCDEF";
	std::string out;
	for (const char c : text) {
		const auto byte = static_cast<unsigned char>(c);
		const bool unreserved = (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9') || byte == '-' || byte == '.' || byte == '_' || byte == '~';
		if (unreserved) {
			out.push_back(c);
		} else {
			out.push_back('%');
			out.push_back(kHex[byte >> 4]);
			out.push_back(kHex[byte & 0x0F]);
		}
	}
	return out;
}

std::int64_t dateValue(const PlistValue* value)
{
	std::int64_t seconds = 0;
	if (value != nullptr && value->is<PlistDate>() && parseIso8601(value->as<PlistDate>().iso8601, seconds)) {
		return seconds;
	}
	return 0;
}

bool boolValue(const PlistValue* value)
{
	return value != nullptr && value->is<bool>() && value->as<bool>();
}

std::string stringValue(const PlistValue* value)
{
	return value != nullptr ? value->toString() : std::string();
}

PlistDate plistDate(std::int64_t seconds)
{
	std::string text = formatIso8601(seconds);
	return PlistDate{std::move(text)};
}

std::filesystem::path homeDirectory()
{
#if defined(__APPLE__)
	if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
		return home;
	}
	if (const passwd* entry = getpwuid(getuid()); entry != nullptr && entry->pw_dir != nullptr) {
		return entry->pw_dir;
	}
#endif
	return {};
}

std::int64_t settingTime(const LicensingSettings& settings, const char* key)
{
	std::int64_t seconds = 0;
	if (auto found = settings.find(key); found != settings.end() && found->second.is<std::string>()) {
		parseIso8601(found->second.as<std::string>(), seconds);
	}
	return seconds;
}

std::string settingText(const LicensingSettings& settings, const char* key)
{
	auto found = settings.find(key);
	return found != settings.end() && found->second.is<std::string>() ? found->second.as<std::string>() : std::string();
}

bool settingFlag(const LicensingSettings& settings, const char* key, bool fallback)
{
	auto found = settings.find(key);
	return found != settings.end() && found->second.is<bool>() ? found->second.as<bool>() : fallback;
}

StoreKitTrust trustFromSettings(const LicensingSettings& settings)
{
	StoreKitTrust trust;
	trust.bundleId = settingText(settings, "bundleId");
	const std::string application = settingText(settings, "application");
	if (trust.bundleId.empty() && !application.empty() && application.front() != '/') {
		trust.bundleId = application;
	}
	trust.requireSignature = settingFlag(settings, "verifySignature", true);
	return trust;
}

}  // namespace

std::string_view toString(StoreKitAction action) noexcept
{
	switch (action) {
	case StoreKitAction::Buy:
		return "buy";
	case StoreKitAction::Show:
		return "show";
	case StoreKitAction::Refresh:
		return "refresh";
	case StoreKitAction::Restore:
		return "restore";
	}
	return "buy";
}

std::string storeKitActionUrl(StoreKitAction action, std::string_view productId)
{
	return std::string(kStoreKitUrlScheme) + "://" + std::string(toString(action)) + "?product=" + percentEncoded(productId);
}

// ---- record --------------------------------------------------------------------------------------

LicenseStatus StoreKitEntitlementRecord::status(std::int64_t now) const noexcept
{
	if (revokedAt != 0) {
		return LicenseStatus::Revoked;
	}
	if (expiresAt == 0 || expiresAt > now) {
		return isTrial ? LicenseStatus::Trial : LicenseStatus::Licensed;
	}
	return inGracePeriod ? LicenseStatus::OfflineGrace : LicenseStatus::Expired;
}

LicenseEntitlement StoreKitEntitlementRecord::entitlement(std::int64_t now) const
{
	LicenseEntitlement e;
	e.productId = productId;
	e.providerName = std::string(kStoreKitProviderName);
	e.status = status(now);
	e.kind = kind;
	e.issuedAt = purchaseDate;
	e.expiresAt = expiresAt;
	e.willRenew = willRenew;
	e.inBillingRetry = inBillingRetry;
	e.activationId = originalTransactionId;
	return e;
}

PlistValue StoreKitEntitlementRecord::toPlist() const
{
	// The keys follow the wrapper app's encoder.
	PlistValue out;
	out.set("productID", productId);
	if (!originalTransactionId.empty()) {
		out.set("originalTransactionID", originalTransactionId);
	}
	out.set("kind", static_cast<std::int64_t>(kind));
	out.set("isTrial", isTrial);
	if (purchaseDate != 0) {
		out.set("purchaseDate", plistDate(purchaseDate));
	}
	if (expiresAt != 0) {
		out.set("expiresAt", plistDate(expiresAt));
	}
	if (revokedAt != 0) {
		out.set("revokedAt", plistDate(revokedAt));
	}
	out.set("willRenew", willRenew);
	out.set("inBillingRetry", inBillingRetry);
	out.set("inGracePeriod", inGracePeriod);
	out.set("verifiedAt", plistDate(verifiedAt));
	if (!jws.empty()) {
		out.set("jws", jws);
	}
	return out;
}

bool StoreKitEntitlementRecord::fromPlist(const PlistValue& plist, StoreKitEntitlementRecord& out)
{
	if (!plist.is<PlistDict>()) {
		return false;
	}
	StoreKitEntitlementRecord record;
	record.productId = stringValue(plist.get("productID"));
	if (record.productId.empty()) {
		return false;
	}
	record.originalTransactionId = stringValue(plist.get("originalTransactionID"));
	// The wrapper app writes the kind as FxGrip's enum value; an unknown value reads perpetual,
	// as it does there.
	const std::int64_t kind = plist.get("kind") != nullptr ? plist.get("kind")->toInteger(0) : 0;
	record.kind = kind >= 0 && kind <= static_cast<std::int64_t>(LicenseKind::Trial) ? static_cast<LicenseKind>(kind) : LicenseKind::Perpetual;
	record.isTrial = boolValue(plist.get("isTrial"));
	record.purchaseDate = dateValue(plist.get("purchaseDate"));
	record.expiresAt = dateValue(plist.get("expiresAt"));
	record.revokedAt = dateValue(plist.get("revokedAt"));
	record.willRenew = boolValue(plist.get("willRenew"));
	record.inBillingRetry = boolValue(plist.get("inBillingRetry"));
	record.inGracePeriod = boolValue(plist.get("inGracePeriod"));
	record.verifiedAt = dateValue(plist.get("verifiedAt"));
	record.jws = stringValue(plist.get("jws"));
	out = std::move(record);
	return true;
}

// ---- store ---------------------------------------------------------------------------------------

std::map<std::string, StoreKitEntitlementRecord> StoreKitEntitlementStore::records() const
{
	std::map<std::string, StoreKitEntitlementRecord> out;
	std::ifstream in(file_, std::ios::binary);
	if (!in) {
		return out;
	}
	std::ostringstream text;
	text << in.rdbuf();
	PlistValue root;
	if (parsePlist(text.str(), root) || !root.is<PlistDict>()) {
		return out;
	}
	for (const auto& [key, value] : root.as<PlistDict>()) {
		StoreKitEntitlementRecord record;
		if (StoreKitEntitlementRecord::fromPlist(value, record)) {
			out.emplace(key, std::move(record));
		}
	}
	return out;
}

std::optional<StoreKitEntitlementRecord> StoreKitEntitlementStore::record(std::string_view productId) const
{
	std::map<std::string, StoreKitEntitlementRecord> all = records();
	auto found = all.find(std::string(productId));
	if (found == all.end()) {
		return std::nullopt;
	}
	return std::move(found->second);
}

Error StoreKitEntitlementStore::save(const std::map<std::string, StoreKitEntitlementRecord>& records) const
{
	std::error_code ec;
	std::filesystem::create_directories(file_.parent_path(), ec);
	PlistValue root{PlistDict{}};
	for (const auto& [key, record] : records) {
		root.set(key, record.toPlist());
	}
	const std::filesystem::path temporary = file_.parent_path() / (file_.filename().string() + ".tmp");
	{
		std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
		if (!out) {
			return Error::make(ErrorCode::Failed, "The entitlement records cannot be written").with("path", temporary.string());
		}
		out << writePlist(root);
		if (!out) {
			return Error::make(ErrorCode::Failed, "The entitlement records cannot be written").with("path", temporary.string());
		}
	}
	std::filesystem::rename(temporary, file_, ec);
	if (ec) {
		return Error::make(ErrorCode::Failed, "The entitlement records cannot be replaced", ec.message()).with("path", file_.string());
	}
	return Error::none();
}

std::filesystem::path StoreKitEntitlementStore::groupContainerFile(std::string_view appGroup)
{
	const std::filesystem::path home = homeDirectory();
	if (appGroup.empty() || home.empty()) {
		return {};
	}
	return home / "Library" / "Group Containers" / std::string(appGroup) / "Library" / "Application Support" / "FxGripStoreKit" / "entitlements.plist";
}

// ---- launcher ------------------------------------------------------------------------------------

StoreKitLauncher storeKitApplicationLauncher(std::string application)
{
#if defined(__APPLE__)
	if (application.empty()) {
		return {};
	}
	return [application = std::move(application)](StoreKitAction action, std::string_view productId) {
		return openApplicationWithUrl(application, storeKitActionUrl(action, productId), action != StoreKitAction::Refresh);
	};
#else
	(void)application;
	return {};
#endif
}

// ---- provider ------------------------------------------------------------------------------------

StoreKitLicensingProvider::StoreKitLicensingProvider(const LicensingSettings& settings)
: appGroup_(settingText(settings, "appGroup")), application_(settingText(settings, "application")), fixedNow_(settingTime(settings, "now"))
{
	std::filesystem::path file = settingText(settings, "path");
	if (file.empty()) {
		file = StoreKitEntitlementStore::groupContainerFile(appGroup_);
	}
	if (!file.empty()) {
		store_.emplace(std::move(file));
	}
	launcher_ = storeKitApplicationLauncher(application_);
	trust_ = trustFromSettings(settings);
}

StoreKitLicensingProvider::StoreKitLicensingProvider(std::filesystem::path recordsFile, StoreKitLauncher launcher, std::int64_t fixedNow, StoreKitTrust trust)
: launcher_(std::move(launcher)), fixedNow_(fixedNow), trust_(std::move(trust))
{
	if (!recordsFile.empty()) {
		store_.emplace(std::move(recordsFile));
	}
}

StoreKitLicensingProvider::~StoreKitLicensingProvider()
{
	std::unique_ptr<FolderWatch> watch;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		watch = std::move(watch_);
		observers_.clear();
	}
}

std::int64_t StoreKitLicensingProvider::now() const
{
	if (fixedNow_ != 0) {
		return fixedNow_;
	}
	return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool StoreKitLicensingProvider::available() const
{
	return store_.has_value();
}

LicenseStatus StoreKitLicensingProvider::status(std::string_view productId)
{
	if (!store_) {
		return LicenseStatus::Unknown;
	}
	const std::optional<StoreKitEntitlementRecord> record = trustedRecord(productId);
	return record ? record->status(now()) : LicenseStatus::Unlicensed;
}

std::optional<StoreKitEntitlementRecord> StoreKitLicensingProvider::trustedRecord(std::string_view productId, Error* problem)
{
	const auto refuse = [problem](Error error) -> std::optional<StoreKitEntitlementRecord> {
		if (problem != nullptr) {
			*problem = std::move(error);
		}
		return std::nullopt;
	};
	if (!store_) {
		return refuse(Error::make(ErrorCode::NotFound, "The StoreKit provider has no records file."));
	}
	std::optional<StoreKitEntitlementRecord> record = store_->record(productId);
	if (!record) {
		return refuse(Error::make(ErrorCode::NotFound, "The product has no App Store record.").with("product", std::string(productId)));
	}
	if (!trust_.requireSignature) {
		return record;
	}
	if (record->jws.empty()) {
		return refuse(Error::make(ErrorCode::Value, "The App Store record carries no signed transaction.").with("product", std::string(productId)));
	}

	std::pair<Error, StoreKitTransaction> checked;
	bool cached = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (auto found = checked_.find(record->jws); found != checked_.end()) {
			checked = found->second;
			cached = true;
		}
	}
	if (!cached) {
		checked.first = verifyStoreKitTransaction(record->jws, checked.second, trust_.anchors);
		std::lock_guard<std::mutex> lock(mutex_);
		// The wrapper app writes one transaction per product, so a few entries cover every product.
		if (checked_.size() >= 64) {
			checked_.clear();
		}
		checked_[record->jws] = checked;
	}
	if (!checked.first.ok()) {
		return refuse(checked.first.with("product", std::string(productId)));
	}
	const StoreKitTransaction& transaction = checked.second;
	if (trust_.bundleId.empty() || transaction.bundleId != trust_.bundleId) {
		return refuse(Error::make(ErrorCode::Value, "The App Store transaction belongs to another app.").with("product", std::string(productId)).with("bundleId", transaction.bundleId));
	}
	if (transaction.productId != productId || record->productId != productId) {
		return refuse(Error::make(ErrorCode::Value, "The App Store transaction is for another product.").with("product", std::string(productId)).with("transactionProduct", transaction.productId));
	}

	record->originalTransactionId = transaction.originalTransactionId;
	record->kind = transaction.isSubscription() ? LicenseKind::Subscription : LicenseKind::Perpetual;
	record->isTrial = transaction.introductoryOffer;
	record->purchaseDate = transaction.purchaseDate;
	record->expiresAt = transaction.expiresAt;
	record->revokedAt = transaction.revokedAt;
	if (record->inGracePeriod && (record->expiresAt == 0 || now() >= record->expiresAt + kStoreKitGraceLimitSeconds)) {
		record->inGracePeriod = false;
	}
	return record;
}

void StoreKitLicensingProvider::startObserving(std::string_view productId, LicenseStatusHandler handler)
{
	if (!store_) {
		return;
	}
	const std::string product(productId);
	bool needsWatch = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		observers_[product] = std::move(handler);
		needsWatch = watch_ == nullptr;
	}
	if (needsWatch) {
		const std::filesystem::path folder = store_->file().parent_path();
		std::error_code ec;
		std::filesystem::create_directories(folder, ec);
		// The folder is watched, because the app's atomic write replaces the file.
		std::unique_ptr<FolderWatch> watch = watchFolder(folder, [this]() {
			std::vector<std::string> products;
			{
				std::lock_guard<std::mutex> lock(mutex_);
				for (const auto& [observed, observer] : observers_) {
					products.push_back(observed);
				}
			}
			for (const std::string& observed : products) {
				reload(observed);
			}
		});
		std::lock_guard<std::mutex> lock(mutex_);
		if (watch_ == nullptr) {
			watch_ = std::move(watch);
		}
	}
	refreshIfStale(product);
}

void StoreKitLicensingProvider::stopObserving(std::string_view productId)
{
	std::unique_ptr<FolderWatch> watch;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		observers_.erase(std::string(productId));
		if (observers_.empty()) {
			watch = std::move(watch_);
		}
	}
	// Destroyed outside the lock: it waits for a running callback, which takes the lock.
}

void StoreKitLicensingProvider::reload(std::string_view productId)
{
	LicenseStatusHandler handler;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		auto found = observers_.find(std::string(productId));
		if (found == observers_.end()) {
			return;
		}
		handler = found->second;
	}
	if (handler) {
		handler(status(productId));
	}
}

std::uint32_t StoreKitLicensingProvider::capabilities() const
{
	std::uint32_t caps = static_cast<std::uint32_t>(LicensingCapability::Entitlement);
	if (launcher_) {
		caps = caps | LicensingCapability::Buy | LicensingCapability::ShowProduct;
	}
	return caps;
}

std::optional<LicenseEntitlement> StoreKitLicensingProvider::entitlement(std::string_view productId)
{
	if (!store_) {
		return std::nullopt;
	}
	const std::optional<StoreKitEntitlementRecord> record = trustedRecord(productId);
	if (!record) {
		return std::nullopt;
	}
	LicenseEntitlement e = record->entitlement(now());
	if (!e.isLicensed()) {
		return std::nullopt;
	}
	return e;
}

bool StoreKitLicensingProvider::launch(StoreKitAction action, std::string_view productId)
{
	return launcher_ && launcher_(action, productId);
}

bool StoreKitLicensingProvider::buy(std::string_view productId)
{
	return launch(StoreKitAction::Buy, productId);
}

bool StoreKitLicensingProvider::showProduct(std::string_view productId)
{
	return launch(StoreKitAction::Show, productId);
}

bool StoreKitLicensingProvider::restorePurchases(std::string_view productId)
{
	return launch(StoreKitAction::Restore, productId);
}

void StoreKitLicensingProvider::refreshIfStale(const std::string& productId)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!refreshed_.insert(productId).second) {
			return;
		}
	}
	const std::optional<StoreKitEntitlementRecord> record = store_ ? store_->record(productId) : std::nullopt;
	const std::int64_t verifiedAt = record ? record->verifiedAt : 0;
	if (now() - verifiedAt > kStoreKitRefreshSeconds) {
		launch(StoreKitAction::Refresh, productId);
	}
}

std::vector<std::string> StoreKitLicensingProvider::hostConfigurationProblems(const std::filesystem::path& bundle)
{
	(void)bundle;
	// The host's process holds no App Group entitlement, so the manifest names the group and
	// the app that the entitlement checks find in FxGrip.
	std::vector<std::string> problems;
	if (!store_) {
		problems.emplace_back("The licensing settings must name the wrapper app's App Group in 'appGroup'");
	}
	if (!launcher_) {
		problems.emplace_back("The licensing settings must name the wrapper app's bundle identifier in 'application'");
	}
	if (trust_.requireSignature && trust_.bundleId.empty()) {
		problems.emplace_back("The licensing settings must name the bundle identifier the App Store transactions carry in 'bundleId', or the app in 'application'");
	}
	return problems;
}

OFXGRIP_NAMESPACE_END
