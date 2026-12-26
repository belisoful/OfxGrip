// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/Descriptor.hpp>

#include "ofxParam.h"

#include <gtest/gtest.h>

using namespace ofxgrip;

TEST(Descriptor, TypeTableCoversTheVocabulary)
{
	HostProfile profile;
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Float, profile), kOfxParamTypeDouble);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Angle, profile), kOfxParamTypeDouble);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Int, profile), kOfxParamTypeInteger);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Toggle, profile), kOfxParamTypeBoolean);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Switch, profile), kOfxParamTypeBoolean);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Point, profile), kOfxParamTypeDouble2D);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Point3D, profile), kOfxParamTypeDouble3D);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::RGB, profile), kOfxParamTypeRGB);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::RGBA, profile), kOfxParamTypeRGBA);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Menu, profile), kOfxParamTypeChoice);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Presets, profile), kOfxParamTypeChoice);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::PushButton, profile), kOfxParamTypePushButton);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Group, profile), kOfxParamTypeGroup);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Section, profile), kOfxParamTypeGroup);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::String, profile), kOfxParamTypeString);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Status, profile), kOfxParamTypeString);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Custom, profile), kOfxParamTypeCustom);
	EXPECT_EQ(ofxParameterTypeFor(ParameterType::WebView, profile), nullptr);
	EXPECT_EQ(ofxParameterTypeFor(ParameterType::LiveImage, profile), nullptr);
	EXPECT_EQ(ofxParameterTypeFor(ParameterType::None, profile), nullptr);
}

TEST(Descriptor, TheValueTypesFxPlugHostsEditHaveOpenFXForms)
{
	HostProfile profile;
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::FontMenu, profile), kOfxParamTypeChoice);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::PathID, profile), kOfxParamTypeCustom);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Gradient, profile), kOfxParamTypeCustom);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Curves, profile), kOfxParamTypeCustom);
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::Histogram, profile), kOfxParamTypeCustom);
	profile.capabilities.supportsStrChoice = true;
	EXPECT_STREQ(ofxParameterTypeFor(ParameterType::FontMenu, profile), kOfxParamTypeStrChoice);
}

TEST(Descriptor, SanitizesLabels)
{
	EXPECT_EQ(sanitizeLabel("a<b>&c", true), "a b  c");
	EXPECT_EQ(sanitizeLabel("tab\there", true), "tab here");
	EXPECT_EQ(sanitizeLabel("caf\xC3\xA9 \xE8\x89\xB2 \xF0\x9F\x8E\xA8", true), "caf\xC3\xA9 \xE8\x89\xB2 \xF0\x9F\x8E\xA8");
	// Latin-1, a cut character, an overlong slash, a surrogate, and a value past the last character.
	EXPECT_EQ(sanitizeLabel("caf\xE9", true), "caf?");
	EXPECT_EQ(sanitizeLabel("\xE8\x89", true), "??");
	EXPECT_EQ(sanitizeLabel("\xC0\xAF", true), "??");
	EXPECT_EQ(sanitizeLabel("\xED\xA0\x80", true), "???");
	EXPECT_EQ(sanitizeLabel("\xF4\x90\x80\x80\x7F", true), "?????");
	EXPECT_EQ(sanitizeLabel("caf\xC3\xA9", false), "caf\xC3\xA9");
}

TEST(Descriptor, FrameworkParametersAreHiddenState)
{
	const std::vector<ParameterSpec> extras = frameworkParameters(EffectManifest{});
	ASSERT_EQ(extras.size(), 1u);
	EXPECT_EQ(extras[0].id, kParameterIdInstanceState);
	EXPECT_EQ(extras[0].key, kInstanceStateParameterKey);
	EXPECT_TRUE(extras[0].hostFlags.has(HostFlag::Hidden));
	EXPECT_TRUE(extras[0].hostFlags.has(HostFlag::NotAnimatable));
	EXPECT_TRUE(extras[0].appFlags.has(AppFlag::NoState));
	EXPECT_FALSE(extras[0].hasState());
}

TEST(Descriptor, TheChannelPropertyAddsTheHiddenNudgeInteger)
{
	EffectManifest m;
	m.properties["channel"] = Value(true);
	const std::vector<ParameterSpec> extras = frameworkParameters(m);
	ASSERT_EQ(extras.size(), 2u);
	const ParameterSpec& channel = extras[0];
	EXPECT_EQ(channel.id, kParameterIdChannel);
	EXPECT_EQ(channel.key, kChannelParameterKey);
	EXPECT_EQ(channel.type, ParameterType::Int);
	EXPECT_TRUE(channel.hostFlags.has(HostFlag::Hidden));
	EXPECT_TRUE(channel.hostFlags.has(HostFlag::NotAnimatable));
	EXPECT_TRUE(channel.hostFlags.has(HostFlag::NoEvaluateOnChange));
	EXPECT_TRUE(channel.hostFlags.has(HostFlag::NoUndo));
	EXPECT_TRUE(channel.appFlags.has(AppFlag::PresetNoValue));
	EXPECT_TRUE(isReservedParameterId(channel.id));
}
