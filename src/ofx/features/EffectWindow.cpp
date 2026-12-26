// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/EffectWindow.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

Error EffectWindow::created(ImageEffect& effect)
{
	name_ = effect.host().effectLabel();
	return Error::none();
}

void EffectWindow::destroyed(ImageEffect&) noexcept
{
	close();
}

OFXGRIP_NAMESPACE_END
