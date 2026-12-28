// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Digest.hpp>
#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/core/StoreKitTransaction.hpp>

#include "StoreKitFixtures.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

using namespace ofxgrip;
namespace fixtures = ofxgrip::testing::storekit;

namespace {

Bytes der(const char* base64)
{
	Bytes out;
	EXPECT_TRUE(base64Decode(base64, out));
	return out;
}

std::int64_t at(const char* iso)
{
	std::int64_t seconds = 0;
	EXPECT_TRUE(parseIso8601(iso, seconds)) << iso;
	return seconds;
}

std::string part(std::string_view jws, int index)
{
	std::size_t start = 0;
	for (int i = 0; i < index; ++i) {
		start = jws.find('.', start) + 1;
	}
	const std::size_t end = jws.find('.', start);
	return std::string(jws.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
}

class StoreKitSignature : public ::testing::Test {
protected:
	void SetUp() override
	{
#if !defined(__APPLE__)
		GTEST_SKIP() << "App Store signatures are checked only on the Mac";
#endif
	}
	static Error check(const std::string& jws, const char* root = fixtures::kTestRoot)
	{
		StoreKitTransaction transaction;
		return verifyStoreKitTransaction(jws, transaction, {der(root)});
	}
};

}  // namespace

TEST(StoreKitTransaction, ReadsTheSignedFields)
{
	StoreKitTransaction transaction;
	std::vector<Bytes> chain;
	std::string signingInput;
	Bytes signature;
	ASSERT_TRUE(parseStoreKitJws(fixtures::kPerpetual, transaction, chain, signingInput, signature).ok());
	EXPECT_EQ(transaction.productId, "com.example.forge.pro");
	EXPECT_EQ(transaction.bundleId, fixtures::kBundleId);
	EXPECT_EQ(transaction.originalTransactionId, "2000000123456789");
	EXPECT_EQ(transaction.type, "Non-Consumable");
	EXPECT_FALSE(transaction.isSubscription());
	EXPECT_EQ(transaction.environment, "Production");
	EXPECT_EQ(transaction.purchaseDate, at("2026-11-01T09:30:00Z"));
	EXPECT_EQ(transaction.signedDate, at("2026-12-20T08:00:00Z"));
	EXPECT_EQ(transaction.expiresAt, 0);
	EXPECT_EQ(chain.size(), 3u);
	EXPECT_EQ(signature.size(), 64u);
	EXPECT_EQ(signingInput, part(fixtures::kPerpetual, 0) + "." + part(fixtures::kPerpetual, 1));

	ASSERT_TRUE(parseStoreKitJws(fixtures::kMonthly, transaction, chain, signingInput, signature).ok());
	EXPECT_TRUE(transaction.isSubscription());
	EXPECT_TRUE(transaction.introductoryOffer);
	EXPECT_EQ(transaction.environment, "Sandbox");
	EXPECT_EQ(transaction.expiresAt, at("2026-12-31T00:00:00Z"));

	ASSERT_TRUE(parseStoreKitJws(fixtures::kRevoked, transaction, chain, signingInput, signature).ok());
	EXPECT_EQ(transaction.revokedAt, at("2026-12-02T00:00:00Z"));
}

TEST(StoreKitTransaction, RefusesTextThatIsNotAnES256Jws)
{
	StoreKitTransaction transaction;
	std::vector<Bytes> chain;
	std::string signingInput;
	Bytes signature;
	const std::string header = part(fixtures::kPerpetual, 0);
	const std::string payload = part(fixtures::kPerpetual, 1);
	const std::string tail = part(fixtures::kPerpetual, 2);
	// {"alg":"none"}
	const std::string unsignedHeader = "eyJhbGciOiJub25lIn0";
	for (const std::string& text : {std::string(), std::string("a.b"), header + "." + payload + "." + tail + ".d", header + ".!!." + tail, unsignedHeader + "." + payload + "." + tail, header + "." + payload + ".c2hvcnQ"}) {
		EXPECT_EQ(parseStoreKitJws(text, transaction, chain, signingInput, signature).code(), ErrorCode::Format) << text.substr(0, 40);
	}
}

TEST(StoreKitTransaction, PinsAppleRootCaG3)
{
	EXPECT_EQ(hexDigest(sha256(appleRootCaG3())), "63343abfb89a6a03ebb57e9b3f5fa7be7c4f5c756f3017b3a8c488c3653e9179");
}

TEST_F(StoreKitSignature, AcceptsTransactionsSignedThroughTheAnchor)
{
	StoreKitTransaction transaction;
	ASSERT_TRUE(verifyStoreKitTransaction(fixtures::kPerpetual, transaction, {der(fixtures::kTestRoot)}).ok());
	EXPECT_EQ(transaction.productId, "com.example.forge.pro");
	EXPECT_TRUE(check(fixtures::kMonthly).ok());
	EXPECT_TRUE(check(fixtures::kRevoked).ok());
}

TEST_F(StoreKitSignature, RefusesAChainToAnotherRoot)
{
	EXPECT_FALSE(check(fixtures::kPerpetual, fixtures::kOtherRoot).ok());
	StoreKitTransaction transaction;
	EXPECT_FALSE(verifyStoreKitTransaction(fixtures::kPerpetual, transaction).ok()) << "Apple Root CA - G3 is the default anchor";
}

TEST_F(StoreKitSignature, RefusesALeafWithoutTheAppStoreMarker)
{
	const Error e = check(fixtures::kWithoutMarker);
	EXPECT_FALSE(e.ok());
	EXPECT_NE(e.describe().find("marker"), std::string::npos) << e.describe();
}

TEST_F(StoreKitSignature, RefusesASigningDateOutsideTheChain)
{
	EXPECT_FALSE(check(fixtures::kSignedAfterTheChain).ok());
}

TEST_F(StoreKitSignature, RefusesXcodesLocalStore)
{
	EXPECT_FALSE(check(fixtures::kXcodeEnvironment).ok());
}

TEST_F(StoreKitSignature, RefusesAChangedPayloadOrSignature)
{
	const std::string header = part(fixtures::kPerpetual, 0);
	const std::string signature = part(fixtures::kPerpetual, 2);
	EXPECT_FALSE(check(header + "." + part(fixtures::kMonthly, 1) + "." + signature).ok());
	std::string flipped = signature;
	flipped[10] = flipped[10] == 'A' ? 'B' : 'A';
	EXPECT_FALSE(check(header + "." + part(fixtures::kPerpetual, 1) + "." + flipped).ok());
}

TEST(StoreKitTransaction, ATimeOutOfRangeReadsWithoutUndefinedBehavior)
{
	const auto part = [](std::string_view text) {
		std::string out = base64Encode(Bytes(text.begin(), text.end()));
		while (!out.empty() && out.back() == '=') {
			out.pop_back();
		}
		std::replace(out.begin(), out.end(), '+', '-');
		std::replace(out.begin(), out.end(), '/', '_');
		return out;
	};
	const std::string jws = part(R"({"alg":"ES256","x5c":["AAAA","AAAA"]})") + "." + part(R"({"productId":"p","bundleId":"b","signedDate":1e300})") + "." + part(std::string(64, 'a'));
	StoreKitTransaction transaction;
	EXPECT_FALSE(verifyStoreKitTransaction(jws, transaction).ok());
}
