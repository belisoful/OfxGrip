// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ParameterExtension.hpp>

#include "FakeServices.hpp"

#include <gtest/gtest.h>

#include <algorithm>

using namespace ofxgrip;
using ofxgrip::testing::FakeEffectHost;

namespace {

constexpr ParameterId kToggle = 30;
constexpr ParameterId kShape = 31;

EffectManifest manifestWith(std::vector<ParameterSpec> specs)
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.test.paramext";
	m.parameters = std::move(specs);
	return m;
}

}  // namespace

TEST(ParameterExtension, TheDeclarationCarriesTheExtensionTag)
{
	ToggleExtension toggle(kToggle, "bypass", "Bypass", true);
	const ParameterSpec declared = toggle.declaration();
	EXPECT_EQ(declared.id, kToggle);
	EXPECT_EQ(declared.type, ParameterType::Toggle);
	EXPECT_NE(std::find(declared.tags.begin(), declared.tags.end(), "extension:ToggleExtension"), declared.tags.end());
	EXPECT_TRUE(toggle.spec().tags.empty());
	EXPECT_EQ(toggle.declaration().tags.size(), declared.tags.size());
}

TEST(ParameterExtension, AToggleReadsAndWritesItsParameter)
{
	ToggleExtension* toggle = nullptr;
	auto owned = std::make_unique<ToggleExtension>(kToggle, "bypass", "Bypass", true);
	toggle = owned.get();
	FakeEffectHost host(manifestWith({owned->declaration()}));
	ExtensionSystem system(host);
	ASSERT_EQ(system.load(std::move(owned)), toggle);
	EXPECT_TRUE(toggle->bound());
	EXPECT_TRUE(toggle->isOn());
	ASSERT_TRUE(toggle->setOn(false).ok());
	EXPECT_FALSE(toggle->isOn());
	EXPECT_FALSE(toggle->isOn(0));
}

TEST(ParameterExtension, ACustomExtensionHoldsADictionary)
{
	auto owned = std::make_unique<CustomExtension>(kShape, "shape", "Shape");
	CustomExtension* custom = owned.get();
	FakeEffectHost host(manifestWith({owned->declaration()}));
	ExtensionSystem system(host);
	ASSERT_EQ(system.load(std::move(owned)), custom);
	EXPECT_FALSE(custom->dictionary().has_value());
	ValueDictionary d;
	d.setNumber(0.25);
	ASSERT_TRUE(custom->setDictionary(d).ok());
	const std::optional<ValueDictionary> read = custom->dictionary();
	ASSERT_TRUE(read.has_value());
	EXPECT_EQ(read->numberAt(), std::optional<double>(0.25));
	std::string text;
	ASSERT_TRUE(custom->text(text).ok());
	EXPECT_FALSE(text.empty());
}

TEST(ParameterExtension, DeclinesWhenTheHostLeftTheParameterOut)
{
	FakeEffectHost host(manifestWith({}));
	ExtensionSystem system(host);
	EXPECT_EQ(system.load(std::make_unique<ToggleExtension>(kToggle, "bypass", "Bypass", true)), nullptr);
	ToggleExtension loose(kToggle, "bypass", "Bypass", true);
	EXPECT_FALSE(loose.setOn(false).ok());
	EXPECT_TRUE(loose.isOn());
}
