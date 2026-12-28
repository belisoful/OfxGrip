// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/LicensingSeam.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/core/Number.hpp>

#include <nlohmann/json.hpp>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using Json = nlohmann::json;

constexpr std::string_view kEntitlementMagic = "OGLE";
constexpr std::uint16_t kEntitlementVersion = 1;

std::string lower(std::string_view text)
{
	std::string out(text);
	for (char& c : out) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return out;
}

std::int64_t daysFromCivil(std::int64_t y, unsigned m, unsigned d) noexcept
{
	// Howard Hinnant's algorithm.
	y -= m <= 2 ? 1 : 0;
	const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
	const std::int64_t yoe = y - era * 400;
	const std::int64_t doy = (153 * (static_cast<std::int64_t>(m) + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

void civilFromDays(std::int64_t z, std::int64_t& y, unsigned& m, unsigned& d) noexcept
{
	z += 719468;
	const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	const std::int64_t doe = z - era * 146097;
	const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = yoe + era * 400;
	const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	const std::int64_t mp = (5 * doy + 2) / 153;
	d = static_cast<unsigned>(doy - (153 * mp + 2) / 5 + 1);
	m = static_cast<unsigned>(mp < 10 ? mp + 3 : mp - 9);
	y += m <= 2 ? 1 : 0;
}

bool digits(std::string_view text, std::size_t from, std::size_t count, std::int64_t& out) noexcept
{
	if (from + count > text.size()) {
		return false;
	}
	out = 0;
	for (std::size_t i = from; i < from + count; ++i) {
		if (text[i] < '0' || text[i] > '9') {
			return false;
		}
		out = out * 10 + (text[i] - '0');
	}
	return true;
}

std::int64_t daysInMonth(std::int64_t year, std::int64_t month) noexcept
{
	if (month == 2) {
		return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0) ? 29 : 28;
	}
	return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
}

/*! The position after a fraction of a second at `at`, or `at` where none is. */
std::size_t pastFraction(std::string_view text, std::size_t at) noexcept
{
	if (text.size() < at + 2 || text[at] != '.') {
		return at;
	}
	std::size_t end = at + 1;
	while (end < text.size() && text[end] >= '0' && text[end] <= '9') {
		++end;
	}
	return end == at + 1 ? at : end;
}

/*! The seconds a zone is ahead of UTC: `Z`, `+hh:mm`, `+hhmm`, `+hh`, or nothing for UTC. */
bool zoneOffset(std::string_view text, std::int64_t& out) noexcept
{
	out = 0;
	if (text.empty() || text == "Z") {
		return true;
	}
	if (text[0] != '+' && text[0] != '-') {
		return false;
	}
	std::int64_t hours = 0;
	std::int64_t minutes = 0;
	if (!digits(text, 1, 2, hours)) {
		return false;
	}
	std::string_view rest = text.substr(3);
	if (rest.starts_with(':') && rest.size() == 3) {
		rest.remove_prefix(1);
	}
	if (!rest.empty() && (rest.size() != 2 || !digits(rest, 0, 2, minutes))) {
		return false;
	}
	if (hours > 23 || minutes > 59) {
		return false;
	}
	out = (hours * 3600 + minutes * 60) * (text[0] == '-' ? -1 : 1);
	return true;
}

}  // namespace

bool parseIso8601(std::string_view text, std::int64_t& out) noexcept
{
	std::int64_t year = 0;
	std::int64_t month = 0;
	std::int64_t day = 0;
	if (!digits(text, 0, 4, year) || text.size() < 10 || text[4] != '-' || !digits(text, 5, 2, month) || text[7] != '-' || !digits(text, 8, 2, day)) {
		return false;
	}
	if (month < 1 || month > 12 || day < 1 || day > daysInMonth(year, month)) {
		return false;
	}
	std::int64_t hour = 0;
	std::int64_t minute = 0;
	std::int64_t second = 0;
	std::int64_t zone = 0;
	std::size_t at = 10;
	if (text.size() > at) {
		if ((text[at] != 'T' && text[at] != ' ') || !digits(text, 11, 2, hour) || text.size() < 16 || text[13] != ':' || !digits(text, 14, 2, minute)) {
			return false;
		}
		at = 16;
		if (text.size() > at && text[at] == ':') {
			if (!digits(text, 17, 2, second)) {
				return false;
			}
			at = pastFraction(text, 19);
		}
		// A leap second reads as the second after it.
		if (hour > 23 || minute > 59 || second > 60 || !zoneOffset(text.substr(at), zone)) {
			return false;
		}
	}
	out = daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day)) * 86400 + hour * 3600 + minute * 60 + second - zone;
	return true;
}

std::string formatIso8601(std::int64_t seconds)
{
	const std::int64_t days = seconds >= 0 ? seconds / 86400 : (seconds - 86399) / 86400;
	const std::int64_t rest = seconds - days * 86400;
	std::int64_t y = 0;
	unsigned m = 0;
	unsigned d = 0;
	civilFromDays(days, y, m, d);
	// Sized for the widest value every field's type can print, which is what GCC's
	// -Wformat-truncation checks against.
	char buffer[128];
	std::snprintf(buffer, sizeof buffer, "%04lld-%02u-%02uT%02lld:%02lld:%02lldZ", static_cast<long long>(y), m, d, static_cast<long long>(rest / 3600), static_cast<long long>(rest % 3600 / 60), static_cast<long long>(rest % 60));
	return buffer;
}

std::string_view toString(LicenseStatus status) noexcept
{
	switch (status) {
	case LicenseStatus::Unknown: return "unknown";
	case LicenseStatus::InvalidProduct: return "invalidProduct";
	case LicenseStatus::Unlicensed: return "unlicensed";
	case LicenseStatus::Licensed: return "licensed";
	case LicenseStatus::Trial: return "trial";
	case LicenseStatus::Expired: return "expired";
	case LicenseStatus::OfflineGrace: return "offlineGrace";
	case LicenseStatus::Revoked: return "revoked";
	}
	return "unknown";
}

bool parseLicenseStatus(std::string_view text, LicenseStatus& out) noexcept
{
	for (LicenseStatus s : {LicenseStatus::Unknown, LicenseStatus::InvalidProduct, LicenseStatus::Unlicensed, LicenseStatus::Licensed, LicenseStatus::Trial, LicenseStatus::Expired, LicenseStatus::OfflineGrace, LicenseStatus::Revoked}) {
		if (toString(s) == text) {
			out = s;
			return true;
		}
	}
	return false;
}

std::string_view toString(LicenseKind kind) noexcept
{
	switch (kind) {
	case LicenseKind::Perpetual: return "perpetual";
	case LicenseKind::Subscription: return "subscription";
	case LicenseKind::Trial: return "trial";
	}
	return "perpetual";
}

bool parseLicenseKind(std::string_view text, LicenseKind& out) noexcept
{
	for (LicenseKind k : {LicenseKind::Perpetual, LicenseKind::Subscription, LicenseKind::Trial}) {
		if (toString(k) == text) {
			out = k;
			return true;
		}
	}
	return false;
}

// ---- entitlement --------------------------------------------------------------------------------

Bytes LicenseEntitlement::encode() const
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kEntitlementMagic);
	w.u16(kEntitlementVersion);
	w.str(productId);
	w.str(providerName);
	w.u8(static_cast<std::uint8_t>(status));
	w.u8(static_cast<std::uint8_t>(kind));
	w.str(email);
	w.f64(static_cast<double>(issuedAt));
	w.f64(static_cast<double>(expiresAt));
	w.f64(static_cast<double>(updatesUntil));
	w.u8(willRenew ? 1 : 0);
	w.u8(inBillingRetry ? 1 : 0);
	w.str(activationId);
	w.str(machineId);
	return out;
}

Error LicenseEntitlement::decode(std::span<const std::uint8_t> bytes, LicenseEntitlement& out)
{
	ByteReader r(bytes);
	std::uint16_t version = 0;
	LicenseEntitlement e;
	std::uint8_t status = 0;
	std::uint8_t kind = 0;
	std::uint8_t renew = 0;
	std::uint8_t retry = 0;
	double issued = 0;
	double expires = 0;
	double updates = 0;
	if (!r.magic(kEntitlementMagic) || !r.u16(version) || version != kEntitlementVersion || !r.str(e.productId) || !r.str(e.providerName) || !r.u8(status) || !r.u8(kind) || !r.str(e.email) || !r.f64(issued) || !r.f64(expires) || !r.f64(updates)
	    || !r.u8(renew) || !r.u8(retry) || !r.str(e.activationId) || !r.str(e.machineId)) {
		return Error::make(ErrorCode::Codec, "The entitlement bytes are unreadable");
	}
	if (status > static_cast<std::uint8_t>(LicenseStatus::Revoked) || kind > static_cast<std::uint8_t>(LicenseKind::Trial)) {
		return Error::make(ErrorCode::Codec, "The entitlement carries an unknown status or kind");
	}
	// An expiry that is no number must not read as none.
	if (!std::isfinite(issued) || !std::isfinite(expires) || !std::isfinite(updates)) {
		return Error::make(ErrorCode::Codec, "The entitlement carries an unreadable date");
	}
	e.status = static_cast<LicenseStatus>(status);
	e.kind = static_cast<LicenseKind>(kind);
	e.issuedAt = integerFrom<std::int64_t>(issued);
	e.expiresAt = integerFrom<std::int64_t>(expires);
	e.updatesUntil = integerFrom<std::int64_t>(updates);
	e.willRenew = renew != 0;
	e.inBillingRetry = retry != 0;
	out = std::move(e);
	return Error::none();
}

std::string LicenseEntitlement::toJson() const
{
	Json j;
	j["productId"] = productId;
	j["providerName"] = providerName;
	j["status"] = std::string(toString(status));
	j["kind"] = std::string(toString(kind));
	if (!email.empty()) {
		j["email"] = email;
	}
	if (issuedAt != 0) {
		j["issuedAt"] = formatIso8601(issuedAt);
	}
	if (expiresAt != 0) {
		j["expiresAt"] = formatIso8601(expiresAt);
	}
	if (updatesUntil != 0) {
		j["updatesUntil"] = formatIso8601(updatesUntil);
	}
	j["willRenew"] = willRenew;
	j["inBillingRetry"] = inBillingRetry;
	if (!activationId.empty()) {
		j["activationId"] = activationId;
	}
	if (!machineId.empty()) {
		j["machineId"] = machineId;
	}
	// A dump throws on invalid UTF-8 otherwise.
	return j.dump(2, ' ', false, Json::error_handler_t::replace);
}

namespace {

/*! Reads the fields. A field of another type throws `Json::exception`. */
Error entitlementFrom(const Json& j, LicenseEntitlement& out)
{
	LicenseEntitlement e;
	e.productId = j.value("productId", "");
	e.providerName = j.value("providerName", "");
	if (e.productId.empty() || e.providerName.empty()) {
		return Error::make(ErrorCode::Codec, "The entitlement names no product or provider");
	}
	if (!parseLicenseStatus(j.value("status", "unknown"), e.status)) {
		return Error::make(ErrorCode::Codec, "The entitlement carries an unknown status");
	}
	if (!parseLicenseKind(j.value("kind", "perpetual"), e.kind)) {
		return Error::make(ErrorCode::Codec, "The entitlement carries an unknown kind");
	}
	e.email = j.value("email", "");
	for (const auto& [name, target] : {std::pair<const char*, std::int64_t*>{"issuedAt", &e.issuedAt}, {"expiresAt", &e.expiresAt}, {"updatesUntil", &e.updatesUntil}}) {
		if (!j.contains(name)) {
			continue;
		}
		if (j[name].is_number()) {
			*target = integerFrom<std::int64_t>(j[name].get<double>());
		} else if (!j[name].is_string() || !parseIso8601(j[name].get<std::string>(), *target)) {
			return Error::make(ErrorCode::Codec, "The entitlement carries an unreadable date").with("field", name);
		}
	}
	e.willRenew = j.value("willRenew", false);
	e.inBillingRetry = j.value("inBillingRetry", false);
	e.activationId = j.value("activationId", "");
	e.machineId = j.value("machineId", "");
	out = std::move(e);
	return Error::none();
}

}  // namespace

Error LicenseEntitlement::fromJson(std::string_view json, LicenseEntitlement& out)
{
	const Json j = Json::parse(json, nullptr, false, true);
	if (j.is_discarded() || !j.is_object()) {
		return Error::make(ErrorCode::Codec, "The entitlement JSON is unreadable");
	}
	try {
		return entitlementFrom(j, out);
	} catch (const Json::exception& e) {
		return Error::make(ErrorCode::Codec, "The entitlement carries a field of the wrong type", e.what());
	}
}

// ---- registry -----------------------------------------------------------------------------------

namespace {

std::mutex& registryMutex()
{
	static std::mutex m;
	return m;
}

std::map<std::string, LicensingProviders::Factory>& registry()
{
	static std::map<std::string, LicensingProviders::Factory> table;
	return table;
}

/*! The functions that register built-in providers and have not run yet. */
struct BuiltIns {
	std::mutex mutex;
	std::vector<void (*)()> pending{&registerBuiltInLicensingProviders};
};

BuiltIns& builtIns()
{
	static BuiltIns table;
	return table;
}

void ensureBuiltIns()
{
	// Held while the functions run, so a second thread waits for the complete table.
	BuiltIns& table = builtIns();
	std::lock_guard<std::mutex> lock(table.mutex);
	for (void (*registerAll)() : table.pending) {
		registerAll();
	}
	table.pending.clear();
}

}  // namespace

void LicensingProviders::registerProvider(std::string_view name, Factory factory)
{
	std::lock_guard<std::mutex> lock(registryMutex());
	registry()[lower(name)] = std::move(factory);
}

std::shared_ptr<LicensingProvider> LicensingProviders::create(std::string_view name, const LicensingSettings& settings)
{
	ensureBuiltIns();
	Factory factory;
	{
		std::lock_guard<std::mutex> lock(registryMutex());
		auto it = registry().find(lower(name));
		if (it == registry().end()) {
			return nullptr;
		}
		factory = it->second;
	}
	return factory ? factory(settings) : nullptr;
}

std::vector<std::string> LicensingProviders::names()
{
	ensureBuiltIns();
	std::lock_guard<std::mutex> lock(registryMutex());
	std::vector<std::string> out;
	for (const auto& [name, factory] : registry()) {
		out.push_back(name);
	}
	return out;
}

void LicensingProviders::addBuiltIns(void (*registerAll)())
{
	BuiltIns& table = builtIns();
	std::lock_guard<std::mutex> lock(table.mutex);
	table.pending.push_back(registerAll);
}

OFXGRIP_NAMESPACE_END
