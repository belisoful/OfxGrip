// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/EntryPoint.hpp>

#include "EffectAdapter.hpp"

#include <ofxgrip/adapters/aegrip/SystemServices.hpp>
#include <ofxgrip/ofx/effect/Registration.hpp>

#include <optional>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! One registered effect. The declaration lives from the registration, or a later load, to an unload. */
struct Registered {
	EffectMaker make;
	std::shared_ptr<const EffectDeclaration> declaration;
	std::vector<Error> problems;
	std::optional<SystemLogScope> log;

	void declare()
	{
		problems.clear();
		declaration = EffectDeclaration::make(make, problems);
	}
};

}  // namespace

int registerEffect(std::string identifier, EffectMaker make)
{
	auto registered = std::make_shared<Registered>();
	registered->make = std::move(make);
	registered->declare();

	EffectRegistration registration;
	registration.identifier = std::move(identifier);
	if (registered->declaration != nullptr) {
		const EffectVersion& version = registered->declaration->descriptor().version;
		registration.major = version.major;
		registration.minor = version.minor * 100 + version.bugfix;
	}
	registration.onLoad = [registered](const ofxgrip::HostProfile&, LogService& log) {
		if (registered->declaration == nullptr) {
			registered->declare();
		}
		for (const Error& problem : registered->problems) {
			log.error(problem.describe());
		}
		if (registered->declaration == nullptr) {
			throw OfxGripException(registered->problems.front());
		}
		registered->log.emplace(log);
	};
	registration.onUnload = [registered] {
		if (registered->declaration != nullptr) {
			registered->declaration->tearDown();
			registered->declaration = nullptr;
		}
		registered->log.reset();
	};
	return ofxgrip::registerEffect(std::move(registration), [registered]() -> std::unique_ptr<ImageEffect> {
		if (registered->declaration == nullptr) {
			throw OfxGripException(Error::make(ErrorCode::Failed, "The effect failed.", "the effect is not loaded"));
		}
		return std::make_unique<EffectAdapter>(registered->declaration);
	});
}

OFXGRIP_AEGRIP_NAMESPACE_END
