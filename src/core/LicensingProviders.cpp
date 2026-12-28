// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/LicensingProviders.hpp>

#include <ofxgrip/core/Digest.hpp>
#include <ofxgrip/core/Number.hpp>
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/SharedFile.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <limits>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using Json = nlohmann::json;

std::int64_t wallClock() noexcept
{
	return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string setting(const LicensingSettings& settings, const char* name, std::string fallback = {})
{
	auto it = settings.find(name);
	if (it == settings.end() || it->second.empty()) {
		return fallback;
	}
	return it->second.is<std::string>() ? it->second.as<std::string>() : it->second.toString();
}

std::int64_t fixedClock(const LicensingSettings& settings)
{
	std::int64_t now = 0;
	const std::string text = setting(settings, "now");
	if (!text.empty() && !parseIso8601(text, now)) {
		return 0;
	}
	return now;
}

std::string readFile(const std::filesystem::path& path)
{
	std::string text;
	return readSharedFile(path, text) ? text : std::string();
}

/*! Whether a field holds a control character. A line break in one would read as the next field of the
    signed text. */
bool holdsControlCharacter(const LicenseEntitlement& entitlement) noexcept
{
	for (const std::string* field : {&entitlement.productId, &entitlement.providerName, &entitlement.email, &entitlement.activationId, &entitlement.machineId}) {
		if (std::any_of(field->begin(), field->end(), [](unsigned char c) { return c < 0x20 || c == 0x7F; })) {
			return true;
		}
	}
	return false;
}

}  // namespace

// ---- static -------------------------------------------------------------------------------------

StaticLicensingProvider::StaticLicensingProvider(const LicensingSettings& settings)
{
	parseLicenseStatus(setting(settings, "status", "licensed"), status_);
	Version v;
	if (Version::parse(setting(settings, "licensedVersion", "0"), v)) {
		licensedMajor = v.major;
	}
}

LicenseStatus StaticLicensingProvider::status(std::string_view)
{
	std::lock_guard<std::mutex> lock(mutex_);
	return status_;
}

LicenseStatus StaticLicensingProvider::statusForVersion(std::string_view productId, unsigned major)
{
	const LicenseStatus base = status(productId);
	if (licensedMajor != 0 && major > licensedMajor && licenseStatusUnlocks(base)) {
		return LicenseStatus::Unlicensed;
	}
	return base;
}

bool StaticLicensingProvider::upgradeAvailable(std::string_view productId)
{
	return licensedMajor != 0 && licenseStatusUnlocks(status(productId));
}

void StaticLicensingProvider::startObserving(std::string_view productId, LicenseStatusHandler handler)
{
	std::lock_guard<std::mutex> lock(mutex_);
	observers_[std::string(productId)] = std::move(handler);
}

void StaticLicensingProvider::stopObserving(std::string_view productId)
{
	std::lock_guard<std::mutex> lock(mutex_);
	observers_.erase(std::string(productId));
}

std::uint32_t StaticLicensingProvider::capabilities() const
{
	return LicensingCapability::Entitlement | LicensingCapability::VersionGating | LicensingCapability::Buy | LicensingCapability::ShowProduct | LicensingCapability::LicenseEntry | LicensingCapability::Deactivation | LicensingCapability::UpdateChecking;
}

std::optional<LicenseEntitlement> StaticLicensingProvider::entitlement(std::string_view)
{
	std::lock_guard<std::mutex> lock(mutex_);
	return entitlement_;
}

bool StaticLicensingProvider::buy(std::string_view)
{
	++buys;
	return true;
}

bool StaticLicensingProvider::showProduct(std::string_view)
{
	++shows;
	return true;
}

bool StaticLicensingProvider::showLicenseEntry(std::string_view)
{
	++entries;
	return true;
}

void StaticLicensingProvider::deactivateLicense(std::string_view productId, LicenseCompletion completion)
{
	++deactivations;
	setStatus(LicenseStatus::Unlicensed);
	completion(status(productId), Error::none());
}

void StaticLicensingProvider::checkForUpdates(std::string_view, std::string_view, bool, LicenseUpdateInfoHandler handler)
{
	++updateChecks;
	LicenseUpdateInfo info;
	info.newVersionFound = true;
	LicenseProductInfo product;
	product.latestVersion = "99.0.0";
	info.product = product;
	handler(info);
}

void StaticLicensingProvider::setStatus(LicenseStatus status)
{
	std::vector<LicenseStatusHandler> handlers;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		status_ = status;
		if (entitlement_) {
			entitlement_->status = status;
		}
		for (const auto& [product, handler] : observers_) {
			handlers.push_back(handler);
		}
	}
	for (const LicenseStatusHandler& handler : handlers) {
		handler(status);
	}
}

void StaticLicensingProvider::setEntitlement(std::optional<LicenseEntitlement> entitlement)
{
	std::lock_guard<std::mutex> lock(mutex_);
	entitlement_ = std::move(entitlement);
}

// ---- trial --------------------------------------------------------------------------------------

TrialLicensingProvider::TrialLicensingProvider(const LicensingSettings& settings)
{
	directory_ = pathFromText(setting(settings, "directory"));
	days_ = std::max(1, integerFrom<int>(settings.count("days") != 0 ? settings.at("days").toDouble(14) : 14));
	fixedNow_ = fixedClock(settings);
}

std::int64_t TrialLicensingProvider::now() const
{
	return fixedNow_ != 0 ? fixedNow_ : wallClock();
}

std::int64_t TrialLicensingProvider::firstRun(std::string_view productId)
{
	const std::string key(productId);
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (auto it = starts_.find(key); it != starts_.end()) {
			return it->second;
		}
	}
	std::int64_t start = 0;
	if (!directory_.empty()) {
		const std::filesystem::path path = directory_ / pathFromText("trial-" + key + ".json");
		const std::string text = readFile(path);
		if (!text.empty()) {
			Json j = Json::parse(text, nullptr, false, true);
			if (j.is_object() && j.contains("firstRun")) {
				if (j["firstRun"].is_number()) {
					start = integerFrom<std::int64_t>(j["firstRun"].get<double>());
				} else if (j["firstRun"].is_string()) {
					parseIso8601(j["firstRun"].get<std::string>(), start);
				}
			}
		}
		// A first run in the future comes from a clock that was wrong, and would not end the trial.
		if (start == 0 || start > now()) {
			start = now();
			std::error_code ec;
			std::filesystem::create_directories(directory_, ec);
			// A folder that takes no file leaves the trial to this process.
			static_cast<void>(writeSharedFile(path, "{\n  \"productId\": " + Json(key).dump() + ",\n  \"firstRun\": \"" + formatIso8601(start) + "\"\n}\n"));
		}
	} else {
		start = now();
	}
	std::lock_guard<std::mutex> lock(mutex_);
	starts_[key] = start;
	return start;
}

double TrialLicensingProvider::remainingDays(std::string_view productId)
{
	const std::int64_t start = firstRun(productId);
	return static_cast<double>(days_) - static_cast<double>(now() - start) / 86400.0;
}

LicenseStatus TrialLicensingProvider::status(std::string_view productId)
{
	return remainingDays(productId) > 0.0 ? LicenseStatus::Trial : LicenseStatus::Expired;
}

void TrialLicensingProvider::startObserving(std::string_view, LicenseStatusHandler) {}

void TrialLicensingProvider::stopObserving(std::string_view) {}

std::optional<LicenseEntitlement> TrialLicensingProvider::entitlement(std::string_view productId)
{
	LicenseEntitlement e;
	e.productId = std::string(productId);
	e.providerName = name();
	e.status = status(productId);
	e.kind = LicenseKind::Trial;
	e.issuedAt = firstRun(productId);
	e.expiresAt = e.issuedAt + static_cast<std::int64_t>(days_) * 86400;
	return e;
}

// ---- file ---------------------------------------------------------------------------------------

FileLicensingProvider::FileLicensingProvider(const LicensingSettings& settings)
{
	directory_ = pathFromText(setting(settings, "directory"));
	secret_ = setting(settings, "secret");
	machineId_ = setting(settings, "machineId");
	fixedNow_ = fixedClock(settings);
}

std::int64_t FileLicensingProvider::now() const
{
	return fixedNow_ != 0 ? fixedNow_ : wallClock();
}

std::filesystem::path FileLicensingProvider::licensePath(std::string_view productId) const
{
	return directory_ / pathFromText(std::string(productId) + ".license");
}

std::string FileLicensingProvider::canonicalText(const LicenseEntitlement& e, unsigned licensedMajor)
{
	std::string out;
	const auto add = [&out](std::string_view field, std::string_view value) { out.append(field).append("=").append(value).append("\n"); };
	add("productId", e.productId);
	add("providerName", e.providerName);
	add("status", toString(e.status));
	add("kind", toString(e.kind));
	add("email", e.email);
	add("issuedAt", std::to_string(e.issuedAt));
	add("expiresAt", std::to_string(e.expiresAt));
	add("updatesUntil", std::to_string(e.updatesUntil));
	add("activationId", e.activationId);
	add("machineId", e.machineId);
	add("licensedMajor", std::to_string(licensedMajor));
	return out;
}

Error FileLicensingProvider::writeLicenseFile(const std::filesystem::path& path, const LicenseEntitlement& entitlement, unsigned licensedMajor, std::string_view secret)
{
	if (secret.empty()) {
		return Error::make(ErrorCode::Value, "A license needs a secret to sign it");
	}
	if (holdsControlCharacter(entitlement)) {
		return Error::make(ErrorCode::Value, "A field of the license holds a control character");
	}
	Json j = Json::parse(entitlement.toJson(), nullptr, false, true);
	// The provider checks the signature against what it reads, so the file must hold what is signed.
	LicenseEntitlement written;
	if (!j.is_object() || LicenseEntitlement::fromJson(j.dump(), written) || canonicalText(written, licensedMajor) != canonicalText(entitlement, licensedMajor)) {
		return Error::make(ErrorCode::Codec, "The entitlement does not serialize");
	}
	j["licensedMajor"] = licensedMajor;
	j["signature"] = hexDigest(hmacSha256(secret, canonicalText(entitlement, licensedMajor)));
	std::error_code ec;
	std::filesystem::create_directories(path.parent_path(), ec);
	return writeSharedFile(path, j.dump(2) + "\n");
}

FileLicensingProvider::Record FileLicensingProvider::read(std::string_view productId) const
{
	return recordFrom(directory_.empty() ? std::string() : readFile(licensePath(productId)), productId);
}

FileLicensingProvider::Record FileLicensingProvider::recordFrom(std::string_view text, std::string_view productId) const
{
	Record record;
	record.entitlement.productId = std::string(productId);
	record.entitlement.providerName = name();
	auto revoked = [&record]() {
		record.status = LicenseStatus::Revoked;
		record.entitlement.status = LicenseStatus::Revoked;
		return record;
	};
	if (text.empty()) {
		record.status = LicenseStatus::Unlicensed;
		record.entitlement.status = LicenseStatus::Unlicensed;
		return record;
	}
	Json j = Json::parse(text, nullptr, false, true);
	LicenseEntitlement e;
	// Anyone can sign with an empty secret.
	if (secret_.empty() || !j.is_object() || LicenseEntitlement::fromJson(text, e) || holdsControlCharacter(e)) {
		return revoked();
	}
	if (const auto major = j.find("licensedMajor"); major != j.end()) {
		if (!major->is_number_unsigned() || major->get<std::uint64_t>() > std::numeric_limits<unsigned>::max()) {
			return revoked();
		}
		record.licensedMajor = major->get<unsigned>();
	}
	Sha256Digest signature{};
	Sha256Digest expected{};
	parseHexDigest(hexDigest(hmacSha256(secret_, canonicalText(e, record.licensedMajor))), expected);
	if (!j.contains("signature") || !j["signature"].is_string() || !parseHexDigest(j["signature"].get<std::string>(), signature) || !digestsEqual(signature, expected)) {
		return revoked();
	}
	if (e.productId != productId || e.providerName != name() || (!e.machineId.empty() && e.machineId != machineId_)) {
		return revoked();
	}
	record.entitlement = e;
	record.status = e.status;
	if (e.expiresAt != 0 && now() > e.expiresAt && licenseStatusUnlocks(e.status)) {
		record.status = LicenseStatus::Expired;
	}
	record.entitlement.status = record.status;
	return record;
}

LicenseStatus FileLicensingProvider::status(std::string_view productId)
{
	const LicenseStatus s = read(productId).status;
	std::lock_guard<std::mutex> lock(mutex_);
	lastStatus_[std::string(productId)] = s;
	return s;
}

LicenseStatus FileLicensingProvider::statusForVersion(std::string_view productId, unsigned major)
{
	const Record record = read(productId);
	if (record.licensedMajor != 0 && major > record.licensedMajor && licenseStatusUnlocks(record.status)) {
		return LicenseStatus::Unlicensed;
	}
	return record.status;
}

bool FileLicensingProvider::upgradeAvailable(std::string_view productId)
{
	const Record record = read(productId);
	return record.licensedMajor != 0 && licenseStatusUnlocks(record.status);
}

void FileLicensingProvider::startObserving(std::string_view productId, LicenseStatusHandler handler)
{
	std::lock_guard<std::mutex> lock(mutex_);
	observers_[std::string(productId)] = std::move(handler);
}

void FileLicensingProvider::stopObserving(std::string_view productId)
{
	std::lock_guard<std::mutex> lock(mutex_);
	observers_.erase(std::string(productId));
}

std::uint32_t FileLicensingProvider::capabilities() const
{
	return LicensingCapability::Entitlement | LicensingCapability::VersionGating | LicensingCapability::Activation | LicensingCapability::Deactivation | (reveal_ ? static_cast<std::uint32_t>(LicensingCapability::LicenseEntry) : 0u);
}

std::optional<LicenseEntitlement> FileLicensingProvider::entitlement(std::string_view productId)
{
	const Record record = read(productId);
	if (record.status == LicenseStatus::Unlicensed) {
		return std::nullopt;
	}
	return record.entitlement;
}

bool FileLicensingProvider::showLicenseEntry(std::string_view)
{
	if (!reveal_ || directory_.empty()) {
		return false;
	}
	std::error_code ec;
	std::filesystem::create_directories(directory_, ec);
	return reveal_(directory_);
}

std::vector<std::string> FileLicensingProvider::hostConfigurationProblems(const std::filesystem::path&)
{
	if (secret_.empty()) {
		return {"The licensing settings have no \"secret\", so every license file reads as revoked"};
	}
	return {};
}

void FileLicensingProvider::activateLicenseKey(std::string_view key, std::string_view productId, LicenseCompletion completion)
{
	// A key is the license file's text. One that unlocks nothing leaves the license that is there.
	if (directory_.empty()) {
		completion(LicenseStatus::Unlicensed, Error::make(ErrorCode::Failed, "The license folder is not set"));
		return;
	}
	if (const LicenseStatus offered = recordFrom(key, productId).status; !licenseStatusUnlocks(offered)) {
		completion(status(productId), Error::make(ErrorCode::Value, "The license key does not unlock the product").with("status", std::string(toString(offered))));
		return;
	}
	std::error_code ec;
	std::filesystem::create_directories(directory_, ec);
	if (Error e = writeSharedFile(licensePath(productId), key)) {
		completion(status(productId), e);
		return;
	}
	reload(productId);
	completion(status(productId), Error::none());
}

void FileLicensingProvider::deactivateLicense(std::string_view productId, LicenseCompletion completion)
{
	std::error_code ec;
	if (!directory_.empty()) {
		std::filesystem::remove(licensePath(productId), ec);
	}
	reload(productId);
	completion(status(productId), Error::none());
}

void FileLicensingProvider::reload(std::string_view productId)
{
	const LicenseStatus fresh = read(productId).status;
	LicenseStatusHandler handler;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		auto last = lastStatus_.find(std::string(productId));
		if (last != lastStatus_.end() && last->second == fresh) {
			return;
		}
		lastStatus_[std::string(productId)] = fresh;
		auto it = observers_.find(std::string(productId));
		if (it != observers_.end()) {
			handler = it->second;
		}
	}
	if (handler) {
		handler(fresh);
	}
}

// ---- registration -------------------------------------------------------------------------------

void registerBuiltInLicensingProviders()
{
	LicensingProviders::registerProvider("static", [](const LicensingSettings& settings) { return std::make_shared<StaticLicensingProvider>(settings); });
	LicensingProviders::registerProvider("trial", [](const LicensingSettings& settings) { return std::make_shared<TrialLicensingProvider>(settings); });
	LicensingProviders::registerProvider("file", [](const LicensingSettings& settings) { return std::make_shared<FileLicensingProvider>(settings); });
}

OFXGRIP_NAMESPACE_END
