// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/EffectWindow.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

class EffectWindow::Window final : public InstanceWindow {
public:
	explicit Window(std::string name) : name_(std::move(name)) {}

private:
	std::string effectName() const override { return name_; }
	std::string name_;
};

Error EffectWindow::started(const Instance& instance) const
{
	windows_.started(instance.id());
	return Error::none();
}

void EffectWindow::teardown()
{
	windows_.clear();
}

std::shared_ptr<InstanceWindow> EffectWindow::of(const std::string& instanceId) const
{
	return windows_.of(instanceId, [&] {
		auto window = std::make_shared<Window>(effectName_);
		if (prepare_) {
			prepare_(*window, instanceId);
		}
		return window;
	});
}

std::shared_ptr<InstanceWindow> EffectWindow::find(const std::string& instanceId) const
{
	return windows_.find(instanceId);
}

OFXGRIP_AEGRIP_NAMESPACE_END
