// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The providers without a store, the entitlement's two forms, and the dates in them.
#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/core/PathText.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>

using namespace ofxgrip;
namespace fs = std::filesystem;

namespace {

std::int64_t at(std::string_view text)
{
	std::int64_t seconds = 0;
	EXPECT_TRUE(parseIso8601(text, seconds)) << text;
	return seconds;
}

class FileLicense : public ::testing::Test {
protected:
	void SetUp() override
	{
		folder = fs::temp_directory_path() / pathFromText("ofxgrip-license-\xD0\x96\xE6\x97\xA5-" + ofxgrip::testing::currentTestTag());
		fs::remove_all(folder);
		fs::create_directories(folder);
	}
	void TearDown() override { fs::remove_all(folder); }

	static LicenseEntitlement entitlement(std::int64_t expiresAt = 0)
	{
		LicenseEntitlement e;
		e.productId = "product";
		e.providerName = "file";
		e.status = LicenseStatus::Licensed;
		e.expiresAt = expiresAt;
		return e;
	}
	LicensingSettings settings(const std::string& secret = "secret") const
	{
		return {{"directory", Value(pathText(folder))}, {"secret", Value(secret)}, {"now", Value("2026-12-27T12:00:00Z")}};
	}
	std::string signedText(const LicenseEntitlement& e, const std::string& secret = "secret") const
	{
		const fs::path file = folder / "signed";
		EXPECT_TRUE(FileLicensingProvider::writeLicenseFile(file, e, 0, secret).ok());
		std::ifstream in(file, std::ios::binary);
		return {std::istreambuf_iterator<char>(in), {}};
	}
	void put(const std::string& text) const { std::ofstream(folder / "product.license", std::ios::binary) << text; }

	fs::path folder;
};

}  // namespace

TEST_F(FileLicense, ASignedLicenseUnlocksUntilItExpires)
{
	FileLicensingProvider provider(settings());
	EXPECT_EQ(provider.status("product"), LicenseStatus::Unlicensed);
	put(signedText(entitlement(at("2026-12-28"))));
	EXPECT_EQ(provider.status("product"), LicenseStatus::Licensed);
	put(signedText(entitlement(at("2026-12-26"))));
	EXPECT_EQ(provider.status("product"), LicenseStatus::Expired);
	put(signedText(entitlement(), "another secret"));
	EXPECT_EQ(provider.status("product"), LicenseStatus::Revoked);
	EXPECT_TRUE(provider.hostConfigurationProblems({}).empty());
}

TEST_F(FileLicense, WithoutASecretNoLicenseIsValid)
{
	EXPECT_EQ(FileLicensingProvider::writeLicenseFile(folder / "product.license", entitlement(), 0, "").code(), ErrorCode::Value);
	put(signedText(entitlement()));
	FileLicensingProvider provider(settings(""));
	EXPECT_EQ(provider.status("product"), LicenseStatus::Revoked);
	EXPECT_EQ(provider.hostConfigurationProblems({}).size(), 1u);
}

TEST_F(FileLicense, AFieldOfTheWrongTypeReadsAsRevoked)
{
	FileLicensingProvider provider(settings());
	for (const char* field : {R"("signature": "00")", R"("signature": 0)", R"("email": 5)", R"("licensedMajor": "x")", R"("licensedMajor": -1)", R"("willRenew": "x")", R"("status": 5)", R"("expiresAt": "soon")"}) {
		put(std::string(R"({"productId": "product", "providerName": "file", "status": "licensed", )") + field + "}");
		LicenseStatus status = LicenseStatus::Unknown;
		EXPECT_NO_THROW(status = provider.status("product")) << field;
		EXPECT_EQ(status, LicenseStatus::Revoked) << field;
	}
	LicenseEntitlement out;
	EXPECT_EQ(LicenseEntitlement::fromJson(R"({"productId": 5, "providerName": "file"})", out).code(), ErrorCode::Codec);
}

TEST_F(FileLicense, ALineBreakIsNotSigned)
{
	LicenseEntitlement e = entitlement();
	e.email = "a\nissuedAt=0\nexpiresAt=5";
	EXPECT_EQ(FileLicensingProvider::writeLicenseFile(folder / "product.license", e, 0, "secret").code(), ErrorCode::Value);
	EXPECT_FALSE(fs::exists(folder / "product.license"));
}

TEST_F(FileLicense, AKeyThatUnlocksNothingLeavesTheLicense)
{
	FileLicensingProvider provider(settings());
	LicenseStatus reported = LicenseStatus::Unknown;
	Error error;
	const auto done = [&](LicenseStatus status, const Error& e) {
		reported = status;
		error = e;
	};
	provider.activateLicenseKey(signedText(entitlement()), "product", done);
	EXPECT_TRUE(error.ok()) << error.describe();
	EXPECT_EQ(reported, LicenseStatus::Licensed);
	for (const std::string& key : {std::string("a typing mistake"), std::string(), signedText(entitlement(at("2026-12-26")))}) {
		provider.activateLicenseKey(key, "product", done);
		EXPECT_EQ(error.code(), ErrorCode::Value);
		EXPECT_EQ(reported, LicenseStatus::Licensed);
	}
	EXPECT_EQ(provider.status("product"), LicenseStatus::Licensed);
}

TEST_F(FileLicense, TheLicenseEntryShowsTheFolder)
{
	FileLicensingProvider provider(settings());
	EXPECT_FALSE(provider.has(LicensingCapability::LicenseEntry));
	EXPECT_FALSE(provider.showLicenseEntry("product"));
	fs::path shown;
	provider.setReveal([&shown](const fs::path& path) {
		shown = path;
		return true;
	});
	EXPECT_TRUE(provider.has(LicensingCapability::LicenseEntry));
	EXPECT_TRUE(provider.showLicenseEntry("product"));
	EXPECT_EQ(shown, folder);
}

TEST_F(FileLicense, ATrialFromTheFutureStartsNow)
{
	std::ofstream(folder / "trial-product.json") << R"({"firstRun": "9999-01-01"})";
	EXPECT_EQ(TrialLicensingProvider(settings()).remainingDays("product"), 14.0);
	// The start is kept, so the trial ends.
	LicensingSettings later = settings();
	later["now"] = Value("2027-01-20");
	EXPECT_EQ(TrialLicensingProvider(later).status("product"), LicenseStatus::Expired);
	std::ofstream(folder / "trial-product.json") << R"({"firstRun": 1e300})";
	EXPECT_EQ(TrialLicensingProvider(settings()).remainingDays("product"), 14.0);
}

TEST(LicenseEntitlement, ANumberOutOfRangeReadsWithoutUndefinedBehavior)
{
	LicenseEntitlement in;
	in.productId = "p";
	in.providerName = "file";
	in.issuedAt = 1'800'000'000;
	Bytes stored = in.encode();
	Bytes number;
	ByteWriter(number).f64(1.8e9);
	const auto place = std::search(stored.begin(), stored.end(), number.begin(), number.end());
	ASSERT_NE(place, stored.end());
	const auto with = [&](double value) {
		Bytes strange;
		ByteWriter(strange).f64(value);
		std::copy(strange.begin(), strange.end(), place);
		return stored;
	};
	LicenseEntitlement out;
	EXPECT_EQ(LicenseEntitlement::decode(with(std::numeric_limits<double>::quiet_NaN()), out).code(), ErrorCode::Codec);
	ASSERT_TRUE(LicenseEntitlement::decode(with(1e300), out).ok());
	EXPECT_EQ(out.issuedAt, std::numeric_limits<std::int64_t>::max());
	ASSERT_TRUE(LicenseEntitlement::fromJson(R"({"productId": "p", "providerName": "file", "expiresAt": 1e300})", out).ok());
	EXPECT_EQ(out.expiresAt, std::numeric_limits<std::int64_t>::max());
	in.email = "\xFF";
	EXPECT_NO_THROW(static_cast<void>(in.toJson()));
}

TEST(Iso8601, ATimeWithAZoneIsThatTime)
{
	const std::int64_t noon = at("2026-10-11T12:00:00Z");
	for (const char* text : {"2026-10-11T12:00", "2026-10-11 12:00:00", "2026-10-11T21:00:00+09:00", "2026-10-11T07:30-0430", "2026-10-11T12:00:00.25Z"}) {
		EXPECT_EQ(at(text), noon) << text;
	}
	EXPECT_EQ(at("2026-10-11"), noon - 12 * 3600);
	EXPECT_EQ(at("2028-02-29T14:00:00+02"), at("2028-02-29T12:00Z"));
	EXPECT_EQ(formatIso8601(noon), "2026-10-11T12:00:00Z");
}

TEST(Iso8601, WhatIsNoDateIsRefused)
{
	std::int64_t seconds = 5;
	for (const char* text : {"", "2026", "2026-13-01", "2026-02-29", "2026-02-31", "2026-04-31", "1900-02-29", "2026-10-11T24:00:00Z", "2026-10-11T99:99:99Z", "2026-10-11T12:00 and more", "2026-10-11T12:00:0", "2026-10-11Z", "2026-10-11T14+02",
	                         "2026-10-11T12:00:00+25:00", "2026-10-11T12:00:00+2:00", "2026-10-11T12:00:00Zone", "2026-10-11T12:00:00.", "2026-10-11T"}) {
		EXPECT_FALSE(parseIso8601(text, seconds)) << text;
	}
	EXPECT_EQ(seconds, 5);
}
