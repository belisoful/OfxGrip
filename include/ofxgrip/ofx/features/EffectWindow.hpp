// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectWindow.hpp
	@brief The feature that gives a native effect's instance a window.

	Introduced in OfxGrip 0.5.0. Add it in `describeInContext`, give it a view (`makeContentView`), and
	present it from a button. The window closes when the instance is destroyed. A host can keep a
	deleted effect's instance alive for its undo, and the window then stays open.
*/
#pragma once

#include <ofxgrip/core/InstanceWindow.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <string>

OFXGRIP_NAMESPACE_BEGIN

class EffectWindow final : public Component, public InstanceWindow {
public:
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;

private:
	std::string effectName() const override { return name_; }
	std::string name_;
};

OFXGRIP_NAMESPACE_END
