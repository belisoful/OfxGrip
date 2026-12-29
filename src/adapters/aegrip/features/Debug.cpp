// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Debug.hpp>

#include <ofxgrip/adapters/aegrip/features/Licensing.hpp>

#include <map>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

const std::map<std::string, LicenseStatus, std::less<>>& forcedStatuses()
{
	static const std::map<std::string, LicenseStatus, std::less<>> statuses{
		{"licenseLicensed", LicenseStatus::Licensed},
		{"licenseTrial", LicenseStatus::Trial},
		{"licenseUnlicensed", LicenseStatus::Unlicensed},
		{"licenseClear", LicenseStatus::Unknown},
	};
	return statuses;
}

}  // namespace

Debug::Debug(std::set<ParameterId> keepHidden, Licensing* licensing) : MenuFeature(kParameterIdDebugMenu, "Debug"), keepHidden_(std::move(keepHidden)), licensing_(licensing) {}

std::vector<PopupEntry> Debug::rows() const
{
	std::vector<PopupEntry> rows{{"debug", "Debug"}, {"reveal", "Reveal hidden parameters"}, {"hide", "Hide parameters again"}};
	if (licensing_ != nullptr) {
		rows.push_back({"licenseLicensed", "License: force Licensed"});
		rows.push_back({"licenseTrial", "License: force Trial"});
		rows.push_back({"licenseUnlicensed", "License: force Unlicensed"});
		rows.push_back({"licenseClear", "License: clear override"});
	}
	return rows;
}

Error Debug::picked(const std::string& key, ParamChange& change) const
{
	if (const auto forced = forcedStatuses().find(key); forced != forcedStatuses().end() && licensing_ != nullptr) {
		licensing_->force(forced->second);
		return Error::none();
	}
	const std::string& id = change.instance().id();
	const std::lock_guard lock(mutex_);
	if (key == "reveal") {
		revealed_.insert(id);
	} else if (revealed_.erase(id) != 0) {
		hiding_.insert(id);
	}
	return Error::none();
}

Error Debug::updateParamsUI(ParamAppearance& params, const Instance& instance) const
{
	bool reveals = false;
	{
		const std::lock_guard lock(mutex_);
		reveals = revealed_.count(instance.id()) != 0;
		if (!reveals && hiding_.erase(instance.id()) == 0) {
			return Error::none();
		}
	}
	for (const ParamSpec& spec : params.table().specs()) {
		if (spec.framework || keepHidden_.count(spec.id) != 0) {
			continue;
		}
		// After a reveal, the visibility rules hide their own parameters again at the next refresh.
		if (reveals || spec.hidden) {
			if (Error error = params.hide(spec.id, !reveals)) {
				return error;
			}
		}
	}
	return Error::none();
}

void Debug::sequenceDestroyed(const Instance& instance) const
{
	const std::lock_guard lock(mutex_);
	revealed_.erase(instance.id());
	hiding_.erase(instance.id());
}

OFXGRIP_AEGRIP_NAMESPACE_END
