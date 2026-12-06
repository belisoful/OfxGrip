// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// One Objective-C class, built into two test bundles under their own prefixes.
#include "OfxGripClassNames.h"

#include <ofxgrip/ofx/Plugin.hpp>

#import <Foundation/Foundation.h>

@interface OGClassProbe : NSObject
@end

@implementation OGClassProbe
@end

namespace {

void registerPlugins()
{
}

}  // namespace

OFXGRIP_BUNDLE(registerPlugins)
