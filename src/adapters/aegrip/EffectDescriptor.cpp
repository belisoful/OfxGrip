// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/EffectDescriptor.hpp>

#include <algorithm>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

Error problem(std::string why)
{
	return Error::make(ErrorCode::InvalidManifest, "The effect's declaration is invalid.", std::move(why));
}

bool isControl(char c) noexcept
{
	const auto u = static_cast<unsigned char>(c);
	return u < 0x20 || u == 0x7F;
}

}  // namespace

Error checkName(std::string_view what, std::string_view name)
{
	if (name.empty()) {
		return problem(std::string(what) + " is empty");
	}
	if (name.size() > kMaxNameBytes) {
		return problem(std::string(what) + " is longer than " + std::to_string(kMaxNameBytes) + " bytes")
			.with("name", std::string(name))
			.with("bytes", std::to_string(name.size()));
	}
	if (std::any_of(name.begin(), name.end(), isControl)) {
		return problem(std::string(what) + " holds a control character");
	}
	return Error::none();
}

std::vector<Error> checkDescriptor(const EffectDescriptor& descriptor)
{
	std::vector<Error> problems;
	const auto check = [&problems](Error error) {
		if (error) {
			problems.push_back(std::move(error));
		}
	};
	check(checkName("the name", descriptor.name));
	check(checkName("the match name", descriptor.matchName));
	check(checkName("the category", descriptor.category));
	if (!descriptor.optionsName.empty()) {
		check(checkName("the name of the options button", descriptor.optionsName));
		check(descriptor.optionsDialog ? Error::none() : problem("optionsName needs optionsDialog"));
	}
	if (std::any_of(descriptor.matchName.begin(), descriptor.matchName.end(), [](char c) { return static_cast<unsigned char>(c) > 0x7E; })) {
		problems.push_back(problem("the match name holds a character outside ASCII"));
	}
	if (descriptor.supportUrl.size() > 255) {
		problems.push_back(problem("the support URL is longer than 255 bytes"));
	}
	const EffectVersion& version = descriptor.version;
	if (version.major > 127 || version.minor > 15 || version.bugfix > 15 || version.build > 511) {
		problems.push_back(problem("a version field is above the limit of 127.15.15 build 511"));
	}
	if (descriptor.rendersOnGpu && descriptor.depth != DeepestDepth::Float) {
		problems.push_back(problem("the effect renders on the GPU and does not render 32-bit float"));
	}
	return problems;
}

OFXGRIP_AEGRIP_NAMESPACE_END
