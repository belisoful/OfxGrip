// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FxFactoryRuntime.mm
	@brief The FxFactory runtime on the Mac, over `FxFactory.framework` opened at run time.

	Introduced in OfxGrip 0.5.0. The framework is opened with `dlopen` and its entry points are
	resolved with `dlsym` against declarations written here from FxFactory's licensing interface
	(FxFactory 9.0.7), so a build needs no FxFactory SDK. An entry point FxFactory added later
	(`FxFactoryGetLicensingStatusForVersion`, `FxFactoryLicenseIsUpgradable`, both 9.0.6) is
	optional, as weak linking makes it in FxGrip.
*/
#import <Foundation/Foundation.h>

#include <ofxgrip/core/FxFactoryLicensing.hpp>

#include <dlfcn.h>

#include <map>
#include <mutex>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr const char* kFrameworkPath = "/Library/Frameworks/FxFactory.framework/FxFactory";

/*! FxFactory's version structure. */
struct FrameworkVersion {
	NSUInteger major;
	NSUInteger minor;
	NSUInteger patch;
};

using StatusChangeHandler = void (^)(NSUInteger status, id _Nullable context);
using ProductInfoHandler = void (^)(NSDictionary* _Nullable productInfo, NSError* _Nullable error);
using UpdatesHandler = void (^)(NSDictionary* _Nonnull response);

/*! The resolved entry points and keys. A null member is an entry point this FxFactory lacks. */
struct Symbols {
	FrameworkVersion (*getVersion)(void) = nullptr;
	NSUInteger (*getLicensingStatus)(NSString*) = nullptr;
	NSUInteger (*getLicensingStatusForVersion)(NSString*, FrameworkVersion) = nullptr;
	BOOL (*licenseIsUpgradable)(NSString*) = nullptr;
	id (*registerStatusHandler)(NSString*, id, StatusChangeHandler) = nullptr;
	BOOL (*unregisterStatusHandler)(NSString*, id) = nullptr;
	BOOL (*performLicensingAction)(NSUInteger, NSString*) = nullptr;
	BOOL (*showContactForm)(NSString*, NSString*, NSString*) = nullptr;
	void (*getProductInfo)(NSString*, dispatch_queue_t, ProductInfoHandler) = nullptr;
	void (*showProductUpdates)(NSString*, NSString*, BOOL, UpdatesHandler) = nullptr;
	BOOL (*isUpdateCheckingEnabled)(NSString*) = nullptr;
	void (*setUpdateCheckingEnabled)(NSString*, BOOL) = nullptr;
	NSString* const* productName = nullptr;
	NSString* const* productLatestVersion = nullptr;
	NSString* const* productRequiredOsVersion = nullptr;
	NSString* const* productRequiredFxFactoryVersion = nullptr;
	NSString* const* productIsDiscontinued = nullptr;
	NSString* const* productPriceInUsd = nullptr;
	NSString* const* updateCheckingEnabled = nullptr;
	NSString* const* updateCheckingPostponed = nullptr;
	NSString* const* updateCheckingNewVersionFound = nullptr;
	NSString* const* updateCheckingError = nullptr;
	NSString* const* updateCheckingProductInfo = nullptr;
};

template <typename T>
void resolve(void* handle, const char* name, T& out)
{
	out = reinterpret_cast<T>(dlsym(handle, name));
}

/*! The symbols, resolved once. Null when the framework does not open or lacks its status
    function, which FxFactory documents as the test for its presence. */
const Symbols* frameworkSymbols()
{
	static const Symbols* symbols = []() -> const Symbols* {
		void* handle = dlopen(kFrameworkPath, RTLD_LAZY | RTLD_LOCAL);
		if (handle == nullptr) {
			return nullptr;
		}
		auto* s = new Symbols();
		resolve(handle, "FxFactoryGetVersion", s->getVersion);
		resolve(handle, "FxFactoryGetLicensingStatus", s->getLicensingStatus);
		resolve(handle, "FxFactoryGetLicensingStatusForVersion", s->getLicensingStatusForVersion);
		resolve(handle, "FxFactoryLicenseIsUpgradable", s->licenseIsUpgradable);
		resolve(handle, "FxFactoryRegisterLicensingStatusChangeHandler", s->registerStatusHandler);
		resolve(handle, "FxFactoryUnregisterLicensingStatusHandler", s->unregisterStatusHandler);
		resolve(handle, "FxFactoryPerformLicensingAction", s->performLicensingAction);
		resolve(handle, "FxFactoryShowContactForm", s->showContactForm);
		resolve(handle, "FxFactoryGetProductInfo", s->getProductInfo);
		resolve(handle, "FxFactoryShowProductUpdates", s->showProductUpdates);
		resolve(handle, "FxFactoryIsProductUpdateCheckingEnabled", s->isUpdateCheckingEnabled);
		resolve(handle, "FxFactorySetProductUpdateCheckingEnabled", s->setUpdateCheckingEnabled);
		resolve(handle, "kFxFactoryLicensingProductName", s->productName);
		resolve(handle, "kFxFactoryLicensingProductLatestVersion", s->productLatestVersion);
		resolve(handle, "kFxFactoryLicensingProductLatestVersionRequiredOSVersion", s->productRequiredOsVersion);
		resolve(handle, "kFxFactoryLicensingProductLatestVersionRequiredFxFactoryVersion", s->productRequiredFxFactoryVersion);
		resolve(handle, "kFxFactoryLicensingProductIsDiscontinued", s->productIsDiscontinued);
		resolve(handle, "kFxFactoryLicensingProductPriceInUSD", s->productPriceInUsd);
		resolve(handle, "kFxFactoryUpdateCheckingEnabled", s->updateCheckingEnabled);
		resolve(handle, "kFxFactoryUpdateCheckingPostponed", s->updateCheckingPostponed);
		resolve(handle, "kFxFactoryUpdateCheckingNewVersionFound", s->updateCheckingNewVersionFound);
		resolve(handle, "kFxFactoryUpdateCheckingError", s->updateCheckingError);
		resolve(handle, "kFxFactoryUpdateCheckingProductInfo", s->updateCheckingProductInfo);
		if (s->getLicensingStatus == nullptr) {
			delete s;
			dlclose(handle);
			return nullptr;
		}
		return s;
	}();
	return symbols;
}

NSString* text(std::string_view value)
{
	NSString* converted = [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding];
	return converted != nil ? converted : @"";
}

NSString* optionalText(std::string_view value)
{
	return value.empty() ? nil : text(value);
}

std::string utf8(NSString* value)
{
	return value.UTF8String != nullptr ? std::string(value.UTF8String) : std::string();
}

id lookup(NSDictionary* dictionary, NSString* const* key)
{
	return key != nullptr && *key != nil ? dictionary[*key] : nil;
}

std::string stringValue(NSDictionary* dictionary, NSString* const* key)
{
	id value = lookup(dictionary, key);
	return [value isKindOfClass:NSString.class] ? utf8(value) : std::string();
}

bool boolValue(NSDictionary* dictionary, NSString* const* key)
{
	id value = lookup(dictionary, key);
	return [value isKindOfClass:NSNumber.class] && [value boolValue];
}

FxFactoryProductInfo productInfoFrom(const Symbols& s, NSDictionary* dictionary)
{
	FxFactoryProductInfo info;
	info.name = stringValue(dictionary, s.productName);
	info.latestVersion = stringValue(dictionary, s.productLatestVersion);
	info.latestVersionRequiredOsVersion = stringValue(dictionary, s.productRequiredOsVersion);
	info.latestVersionRequiredFxFactoryVersion = stringValue(dictionary, s.productRequiredFxFactoryVersion);
	info.discontinued = boolValue(dictionary, s.productIsDiscontinued);
	if (id price = lookup(dictionary, s.productPriceInUsd); [price isKindOfClass:NSNumber.class]) {
		info.priceUsd = [price doubleValue];
	}
	return info;
}

FxFactoryUpdateResponse updateResponseFrom(const Symbols& s, NSDictionary* dictionary)
{
	FxFactoryUpdateResponse response;
	response.checkingEnabled = boolValue(dictionary, s.updateCheckingEnabled);
	response.postponed = boolValue(dictionary, s.updateCheckingPostponed);
	response.newVersionFound = boolValue(dictionary, s.updateCheckingNewVersionFound);
	if (id error = lookup(dictionary, s.updateCheckingError); [error isKindOfClass:NSError.class]) {
		response.error = utf8([error localizedDescription]);
	}
	if (id product = lookup(dictionary, s.updateCheckingProductInfo); [product isKindOfClass:NSDictionary.class]) {
		response.product = productInfoFrom(s, product);
	}
	return response;
}

class MacFxFactoryRuntime final : public FxFactoryRuntime {
public:
	explicit MacFxFactoryRuntime(const Symbols& symbols) : s_(symbols) {}

	bool installed() const override { return true; }

	FxFactoryVersion version() const override
	{
		if (s_.getVersion == nullptr) {
			return {};
		}
		const FrameworkVersion v = s_.getVersion();
		return {static_cast<unsigned>(v.major), static_cast<unsigned>(v.minor), static_cast<unsigned>(v.patch)};
	}

	unsigned licensingStatus(std::string_view productUuid) override
	{
		@autoreleasepool {
			return static_cast<unsigned>(s_.getLicensingStatus(text(productUuid)));
		}
	}

	std::optional<unsigned> licensingStatus(std::string_view productUuid, FxFactoryVersion version) override
	{
		if (s_.getLicensingStatusForVersion == nullptr) {
			return std::nullopt;
		}
		@autoreleasepool {
			return static_cast<unsigned>(s_.getLicensingStatusForVersion(text(productUuid), FrameworkVersion{version.major, version.minor, version.patch}));
		}
	}

	bool licenseIsUpgradable(std::string_view productUuid) override
	{
		if (s_.licenseIsUpgradable == nullptr) {
			return false;
		}
		@autoreleasepool {
			return s_.licenseIsUpgradable(text(productUuid));
		}
	}

	void productInfo(std::string_view productUuid, std::function<void(const std::optional<FxFactoryProductInfo>&, const std::string&)> handler) override
	{
		if (s_.getProductInfo == nullptr) {
			handler(std::nullopt, {});
			return;
		}
		const Symbols* symbols = &s_;
		auto shared = std::make_shared<std::function<void(const std::optional<FxFactoryProductInfo>&, const std::string&)>>(std::move(handler));
		@autoreleasepool {
			// A null queue would put the handler on the main queue, which a render thread may be
			// waiting on.
			s_.getProductInfo(text(productUuid), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^(NSDictionary* info, NSError* error) {
				const std::string failure = error != nil ? utf8(error.localizedDescription) : std::string();
				(*shared)([info isKindOfClass:NSDictionary.class] ? std::optional<FxFactoryProductInfo>(productInfoFrom(*symbols, info)) : std::nullopt, failure);
			});
		}
	}

	bool observeStatus(std::string_view productUuid, std::function<void(unsigned)> handler) override
	{
		stopObservingStatus(productUuid);
		if (s_.registerStatusHandler == nullptr) {
			return false;
		}
		auto shared = std::make_shared<std::function<void(unsigned)>>(std::move(handler));
		@autoreleasepool {
			id registration = s_.registerStatusHandler(text(productUuid), nil, ^(NSUInteger status, id) {
				(*shared)(static_cast<unsigned>(status));
			});
			if (registration == nil) {
				return false;
			}
			std::lock_guard<std::mutex> lock(mutex_);
			registrations_[std::string(productUuid)] = registration;
		}
		return true;
	}

	void stopObservingStatus(std::string_view productUuid) override
	{
		id registration = nil;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			auto found = registrations_.find(std::string(productUuid));
			if (found == registrations_.end()) {
				return;
			}
			registration = found->second;
			registrations_.erase(found);
		}
		if (s_.unregisterStatusHandler != nullptr) {
			@autoreleasepool {
				s_.unregisterStatusHandler(text(productUuid), registration);
			}
		}
	}

	void showProductUpdates(std::string_view productUuid, std::string_view version, bool force, std::function<void(const FxFactoryUpdateResponse&)> handler) override
	{
		if (s_.showProductUpdates == nullptr) {
			return;
		}
		const Symbols* symbols = &s_;
		auto shared = std::make_shared<std::function<void(const FxFactoryUpdateResponse&)>>(std::move(handler));
		@autoreleasepool {
			s_.showProductUpdates(text(productUuid), text(version), force ? YES : NO, ^(NSDictionary* response) {
				if ([response isKindOfClass:NSDictionary.class] && *shared) {
					(*shared)(updateResponseFrom(*symbols, response));
				}
			});
		}
	}

	bool updateCheckingEnabled(std::string_view productUuid) override
	{
		if (s_.isUpdateCheckingEnabled == nullptr) {
			return false;
		}
		@autoreleasepool {
			return s_.isUpdateCheckingEnabled(text(productUuid));
		}
	}

	void setUpdateCheckingEnabled(std::string_view productUuid, bool enabled) override
	{
		if (s_.setUpdateCheckingEnabled != nullptr) {
			@autoreleasepool {
				s_.setUpdateCheckingEnabled(text(productUuid), enabled ? YES : NO);
			}
		}
	}

	bool performLicensingAction(unsigned actions, std::string_view productUuid) override
	{
		if (s_.performLicensingAction == nullptr) {
			return false;
		}
		@autoreleasepool {
			return s_.performLicensingAction(actions, text(productUuid));
		}
	}

	bool contactFormAvailable() const override { return s_.showContactForm != nullptr; }

	bool showContactForm(std::string_view recipient, std::string_view subject, std::string_view message) override
	{
		if (s_.showContactForm == nullptr) {
			return false;
		}
		@autoreleasepool {
			return s_.showContactForm(optionalText(recipient), optionalText(subject), optionalText(message));
		}
	}

private:
	const Symbols& s_;
	std::mutex mutex_;
	std::map<std::string, id> registrations_;
};

}  // namespace

std::shared_ptr<FxFactoryRuntime> makeMacFxFactoryRuntime()
{
	const Symbols* symbols = frameworkSymbols();
	return symbols != nullptr ? std::make_shared<MacFxFactoryRuntime>(*symbols) : nullptr;
}

OFXGRIP_NAMESPACE_END
