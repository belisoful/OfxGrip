// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Licensing.hpp>

#include <ofxgrip/ofx/effect/RenderSnapshot.hpp>

#include <algorithm>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! Tells the feature about the component of one applied effect. It starts after the component and ends
    before it. */
class Licensing::Follower final : public Component {
public:
	Follower(const Licensing& feature, ofxgrip::Licensing& component) : feature_(feature), component_(component) {}
	int priority() const noexcept override { return ofxgrip::Licensing::kPriority; }
	Error created(ImageEffect&) override
	{
		LicenseStatus forced = LicenseStatus::Unknown;
		{
			const std::lock_guard lock(feature_.mutex_);
			feature_.applied_.push_back(&component_);
			forced = feature_.forced_;
		}
		if (forced != LicenseStatus::Unknown) {
			component_.setDebugStatus(forced);
		}
		return Error::none();
	}
	void destroyed(ImageEffect&) noexcept override
	{
		const std::lock_guard lock(feature_.mutex_);
		std::erase(feature_.applied_, &component_);
	}

private:
	const Licensing& feature_;
	ofxgrip::Licensing& component_;
};

namespace {

/*! What `preRender` keeps. */
struct KeptStatus {
	LicenseStatus status{LicenseStatus::Unknown};
};

LicenseStatus statusFor(ofxgrip::LicenseState state) noexcept
{
	switch (state) {
	case ofxgrip::LicenseState::Licensed:
		return LicenseStatus::Licensed;
	case ofxgrip::LicenseState::Trial:
		return LicenseStatus::Trial;
	case ofxgrip::LicenseState::Unlicensed:
		return LicenseStatus::Unlicensed;
	case ofxgrip::LicenseState::Unknown:
		break;
	}
	return LicenseStatus::Unknown;
}

}  // namespace

Licensing::Licensing(LicensingSpec spec, LicensedProduct product, std::shared_ptr<LicensingProvider> provider)
: model_(std::move(spec), product, provider), product_(std::move(product)), provider_(std::move(provider))
{
}

Licensing::Licensing(LicensingSpec spec, LicensedProduct product, const std::shared_ptr<PathService>& paths, std::shared_ptr<LicensingProvider> provider, const std::filesystem::path&)
: Licensing(std::move(spec), std::move(product), std::move(provider))
{
	if (paths != nullptr) {
		// The applied effects share the provider of the model.
		ofxgrip::supplyLicensingDirectory(model_.provider(), paths->userSupportDirectory());
	}
}

Licensing::~Licensing() = default;

void Licensing::setup(EffectDescriptor& descriptor)
{
	descriptor.components.push_back([this](ContextDescriptor& context) {
		ofxgrip::Licensing& component = context.add<ofxgrip::Licensing>(model_.spec(), product_, provider_);
		component.recheck = recheck;
		static_cast<void>(context.add<Follower>(*this, component));
	});
}

Error Licensing::preRender(PreRender& pre) const
{
	if (const ofxgrip::RenderSnapshot* native = pre.native()) {
		pre.keep(KeptStatus{statusFor(native->license())});
	}
	return Error::none();
}

std::vector<ofxgrip::Licensing*> Licensing::applied() const
{
	const std::lock_guard lock(mutex_);
	return applied_;
}

LicenseStatus Licensing::status() const
{
	const std::lock_guard lock(mutex_);
	return applied_.empty() ? LicenseStatus::Unknown : applied_.back()->status();
}

bool Licensing::upgradeAvailable() const
{
	const std::lock_guard lock(mutex_);
	return !applied_.empty() && applied_.back()->upgradeAvailable();
}

std::optional<LicenseEntitlement> Licensing::entitlement() const
{
	const std::lock_guard lock(mutex_);
	return applied_.empty() ? std::nullopt : applied_.back()->entitlement();
}

void Licensing::refresh() const
{
	for (ofxgrip::Licensing* component : applied()) {
		component->refresh();
	}
}

void Licensing::force(LicenseStatus status) const
{
	{
		const std::lock_guard lock(mutex_);
		forced_ = status;
	}
	for (ofxgrip::Licensing* component : applied()) {
		component->setDebugStatus(status);
	}
}

std::vector<std::string> Licensing::configurationProblems() const
{
	const std::vector<ofxgrip::Licensing*> components = applied();
	return components.empty() ? std::vector<std::string>{} : components.back()->hostConfigurationProblems();
}

LicenseStatus Licensing::statusOf(const RenderSnapshot& snapshot) noexcept
{
	const KeptStatus* kept = snapshot.findKept<KeptStatus>();
	return kept == nullptr ? LicenseStatus::Unknown : kept->status;
}

OFXGRIP_AEGRIP_NAMESPACE_END
