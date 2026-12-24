// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  StoreKitTransaction.hpp
	@brief The App Store's signed transaction: its fields and the check of Apple's signature.

	Introduced in OfxGrip 0.5.0. The App Store signs each transaction as a compact JWS: ES256 over
	the header and the payload, with the signing certificate chain in the header's `x5c`. The
	check follows Apple's own server library, offline:
	- the leaf and the intermediate lead to a pinned anchor (Apple Root CA - G3) at the
	  transaction's `signedDate`, so a signature stays valid after its certificates expire;
	- the leaf carries Apple's receipt-signing marker extension (1.2.840.113635.100.6.11.1) and the
	  intermediate Apple's intermediate marker (1.2.840.113635.100.6.2.1);
	- the leaf's P-256 key signs the header and the payload.
	The certificate and signature work runs through Security on the Mac. Elsewhere the check
	reports `Unsupported`, because the App Store sells only Mac software here.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The marker extension of an App Store signing leaf. */
inline constexpr std::string_view kAppStoreLeafMarkerOid = "1.2.840.113635.100.6.11.1";
/*! The marker extension of Apple's Worldwide Developer Relations intermediate. */
inline constexpr std::string_view kAppStoreIntermediateMarkerOid = "1.2.840.113635.100.6.2.1";

/*! Apple Root CA - G3 in DER (SHA-256 fingerprint 63343ABF...653E9179). */
const Bytes& appleRootCaG3();

/*! The fields of a signed transaction the StoreKit provider reads. Times are seconds since the
    Unix epoch; 0 means none. */
struct StoreKitTransaction {
	std::string productId;
	std::string bundleId;
	std::string originalTransactionId;
	std::string transactionId;
	std::string type;          /*!< `Auto-Renewable Subscription`, `Non-Consumable`, ... */
	std::string environment;   /*!< `Production`, `Sandbox`, or `Xcode`. */
	std::int64_t purchaseDate{0};
	std::int64_t expiresAt{0};
	std::int64_t revokedAt{0};
	std::int64_t signedDate{0};
	bool introductoryOffer{false};

	/*! Whether the type is an auto-renewable subscription. */
	bool isSubscription() const noexcept { return type == "Auto-Renewable Subscription"; }
};

/*! Reads a compact JWS without checking it: the payload's fields, the header's DER chain, the
    signing input (`header.payload`), and the raw `r || s` signature. Returns a Format error for
    anything that is not an ES256 JWS with a chain of at least two certificates. */
Error parseStoreKitJws(std::string_view jws, StoreKitTransaction& transaction, std::vector<Bytes>& chain, std::string& signingInput, Bytes& signature);

/*! Checks the chain and the signature as the file brief lists, at `atTime`. `chain` is leaf
    first; a certificate after the intermediate is ignored, because the anchor is pinned. An
    empty `anchors` means Apple Root CA - G3. */
Error verifyAppleSignature(const std::vector<Bytes>& chain, std::string_view signingInput, const Bytes& signature, std::int64_t atTime, const std::vector<Bytes>& anchors = {});

/*! Parses a transaction JWS and checks its signature at its `signedDate`. `transaction` holds
    the fields only when the result is ok. The `Xcode` environment fails, because Xcode signs
    with a local certificate. */
Error verifyStoreKitTransaction(std::string_view jws, StoreKitTransaction& transaction, const std::vector<Bytes>& anchors = {});

OFXGRIP_NAMESPACE_END
