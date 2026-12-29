// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/About.hpp>

#include <ofxgrip/ofx/features/About.hpp>

#include <string>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! OfxGrip's menu with the author's service for the links. */
class LinkingAbout final : public ofxgrip::About {
public:
	LinkingAbout(AboutMenu menu, std::shared_ptr<PathService> paths) : ofxgrip::About(std::move(menu)), paths_(std::move(paths)) {}

protected:
	bool openLink(ImageEffect& effect, const std::string& url) override { return paths_ != nullptr ? paths_->openUrl(url) : ofxgrip::About::openLink(effect, url); }

private:
	std::shared_ptr<PathService> paths_;
};

}  // namespace

void About::setup(EffectDescriptor& descriptor)
{
	descriptor.component<LinkingAbout>(menu_, paths_);
}

OFXGRIP_AEGRIP_NAMESPACE_END
