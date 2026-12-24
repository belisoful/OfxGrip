// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The App Store signature check through Security: the chain to a pinned anchor at a fixed time,
// Apple's marker extensions, and the leaf's ES256 signature.
#include <ofxgrip/core/StoreKitTransaction.hpp>

#import <Foundation/Foundation.h>
#import <Security/Security.h>

OFXGRIP_NAMESPACE_BEGIN

namespace {

Error refusal(std::string developerMessage)
{
	return Error::make(ErrorCode::Value, "The App Store transaction's signature does not check out.", std::move(developerMessage));
}

id certificate(const Bytes& der)
{
	NSData* data = [NSData dataWithBytes:der.data() length:der.size()];
	return CFBridgingRelease(SecCertificateCreateWithData(kCFAllocatorDefault, (__bridge CFDataRef)data));
}

bool hasExtension(id cert, std::string_view oid)
{
	NSString* key = [[NSString alloc] initWithBytes:oid.data() length:oid.size() encoding:NSUTF8StringEncoding];
	NSDictionary* values = CFBridgingRelease(SecCertificateCopyValues((__bridge SecCertificateRef)cert, (__bridge CFArrayRef) @[ key ], nullptr));
	return values[key] != nil;
}

/*! An unsigned big-endian integer as a DER INTEGER. */
void appendInteger(NSMutableData* out, const std::uint8_t* bytes, std::size_t length)
{
	while (length > 1 && bytes[0] == 0) {
		++bytes;
		--length;
	}
	const bool pad = (bytes[0] & 0x80) != 0;
	const std::uint8_t header[2] = {0x02, static_cast<std::uint8_t>(length + (pad ? 1 : 0))};
	[out appendBytes:header length:2];
	if (pad) {
		const std::uint8_t zero = 0;
		[out appendBytes:&zero length:1];
	}
	[out appendBytes:bytes length:length];
}

/*! The JWS signature `r || s` as the DER sequence Security verifies. */
NSData* derSignature(const Bytes& raw)
{
	NSMutableData* integers = [NSMutableData data];
	appendInteger(integers, raw.data(), 32);
	appendInteger(integers, raw.data() + 32, 32);
	NSMutableData* sequence = [NSMutableData data];
	const std::uint8_t header[2] = {0x30, static_cast<std::uint8_t>(integers.length)};
	[sequence appendBytes:header length:2];
	[sequence appendData:integers];
	return sequence;
}

}  // namespace

Error macVerifyAppleSignature(const std::vector<Bytes>& chain, std::string_view signingInput, const Bytes& signature, std::int64_t atTime, const std::vector<Bytes>& anchors)
{
	@autoreleasepool {
		id leaf = certificate(chain[0]);
		id intermediate = certificate(chain[1]);
		if (leaf == nil || intermediate == nil) {
			return refusal("A certificate in the chain is not DER");
		}
		NSMutableArray* anchorCertificates = [NSMutableArray array];
		for (const Bytes& der : anchors) {
			if (id anchor = certificate(der)) {
				[anchorCertificates addObject:anchor];
			}
		}
		if (anchorCertificates.count == 0) {
			return refusal("No anchor certificate");
		}

		SecTrustRef trustRef = nullptr;
		SecPolicyRef policyRef = SecPolicyCreateBasicX509();
		const OSStatus created = SecTrustCreateWithCertificates((__bridge CFArrayRef) @[ leaf, intermediate ], policyRef, &trustRef);
		CFRelease(policyRef);
		if (created != errSecSuccess || trustRef == nullptr) {
			return refusal("SecTrustCreateWithCertificates failed with " + std::to_string(created));
		}
		id trust = CFBridgingRelease(trustRef);
		SecTrustRef evaluated = (__bridge SecTrustRef)trust;
		SecTrustSetAnchorCertificates(evaluated, (__bridge CFArrayRef)anchorCertificates);
		SecTrustSetAnchorCertificatesOnly(evaluated, true);
		SecTrustSetNetworkFetchAllowed(evaluated, false);
		SecTrustSetVerifyDate(evaluated, (__bridge CFDateRef)[NSDate dateWithTimeIntervalSince1970:static_cast<double>(atTime)]);
		CFErrorRef trustError = nullptr;
		if (!SecTrustEvaluateWithError(evaluated, &trustError)) {
			NSError* error = CFBridgingRelease(trustError);
			const char* reason = error.localizedDescription.UTF8String;
			return refusal(std::string("The chain does not lead to the anchor at the signing date: ") + (reason != nullptr ? reason : ""));
		}
		if (!hasExtension(leaf, kAppStoreLeafMarkerOid)) {
			return refusal("The leaf lacks the App Store receipt-signing marker");
		}
		if (!hasExtension(intermediate, kAppStoreIntermediateMarkerOid)) {
			return refusal("The intermediate lacks Apple's intermediate marker");
		}

		id key = CFBridgingRelease(SecCertificateCopyKey((__bridge SecCertificateRef)leaf));
		if (key == nil || !SecKeyIsAlgorithmSupported((__bridge SecKeyRef)key, kSecKeyOperationTypeVerify, kSecKeyAlgorithmECDSASignatureMessageX962SHA256)) {
			return refusal("The leaf's key is not an elliptic-curve key");
		}
		NSDictionary* attributes = CFBridgingRelease(SecKeyCopyAttributes((__bridge SecKeyRef)key));
		if ([attributes[(__bridge NSString*)kSecAttrKeySizeInBits] integerValue] != 256) {
			return refusal("The leaf's key is not a P-256 key");
		}
		NSData* message = [NSData dataWithBytes:signingInput.data() length:signingInput.size()];
		CFErrorRef verifyError = nullptr;
		if (!SecKeyVerifySignature((__bridge SecKeyRef)key, kSecKeyAlgorithmECDSASignatureMessageX962SHA256, (__bridge CFDataRef)message, (__bridge CFDataRef)derSignature(signature), &verifyError)) {
			if (verifyError != nullptr) {
				CFRelease(verifyError);
			}
			return refusal("The leaf's key did not make the signature");
		}
		return Error::none();
	}
}

OFXGRIP_NAMESPACE_END
