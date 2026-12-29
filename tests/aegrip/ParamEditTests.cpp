// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Sample.hpp"

#include <gtest/gtest.h>

using namespace sample;

TEST(ParamEdit, AChangeReadsAndWritesByHandle)
{
	const Declared sample = declare();
	const Everything& effect = *sample.effect;
	TableHost host;
	Instance instance = Instance::create(sample.declaration->descriptor().sequenceType);
	ParamChange change(effect.mode.id, instance, sample.declaration->params(), host);
	EXPECT_TRUE(change.is(effect.mode));
	EXPECT_FALSE(change.is(effect.radius));
	EXPECT_EQ(&change.instance(), &instance);
	EXPECT_EQ(change.entry(effect.mode), "hard");
	EXPECT_TRUE(change.setEntry(effect.mode, "soft").ok());
	EXPECT_EQ(change.value(effect.mode), 1);
	EXPECT_EQ(host.changed, effect.mode.id);
	EXPECT_FALSE(change.setEntry(effect.mode, "none").ok());
	EXPECT_TRUE(change.set(effect.radius, 9999).ok());
	EXPECT_EQ(change.value(effect.radius), 1000);
	EXPECT_TRUE(change.set(effect.gradient, Gradient{2, 3}).ok());
	EXPECT_EQ(change.value(effect.gradient), (Gradient{2, 3}));
	EXPECT_TRUE(change.set(effect.target, Point3D{1, 2, 3}).ok());
}

TEST(ParamEdit, APopupPlaceWithoutAnEntryReadsAsTheDefaultEntry)
{
	const Declared sample = declare();
	TableHost host;
	ParamWriter writer(sample.declaration->params(), host);
	for (const int place : {-1, 0, 100}) {
		host.values[sample.effect->mode.id] = {Value(place), nullptr};
		EXPECT_EQ(writer.entry(sample.effect->mode), "hard") << place;
		EXPECT_FALSE(writer.set(sample.effect->mode, place).ok()) << "a write still names the mistake";
	}
	EXPECT_FALSE(writer.clip());
	EXPECT_EQ(writer.native(), nullptr);
}

TEST(ParamEdit, AHostFailureAndAnUnknownHandleThrow)
{
	const Declared sample = declare();
	TableHost host;
	const ParamReader reader(sample.declaration->params(), host);
	EXPECT_THROW((void)reader.value(AngleParam{500}), OfxGripException);
	host.readError = Error::make(ErrorCode::HostCall, "x", "y");
	EXPECT_THROW((void)reader.value(sample.effect->radius), OfxGripException);
}

TEST(ParamEdit, AppearanceReachesTheHost)
{
	const Declared sample = declare();
	const Everything& effect = *sample.effect;
	TableHost host;
	ParamAppearance full(sample.declaration->params(), host);
	EXPECT_TRUE(full.setHidden(effect.radius, true).ok());
	EXPECT_TRUE(full.setEnabled(effect.count, false).ok());
	EXPECT_EQ(host.changed, effect.count.id);
	EXPECT_TRUE(full.setName(effect.radius, "Size").ok());
	EXPECT_FALSE(full.setName(effect.radius, std::string(32, 'x')).ok());
}
