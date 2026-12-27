// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FlatType.hpp>

#include <gtest/gtest.h>

#include <string>

using namespace ofxgrip;

namespace {

/*! Version 1 held only the name. */
struct Preset {
	static constexpr std::uint16_t kVersion = 2;
	std::string name;
	double amount{0.5};
	bool operator==(const Preset&) const = default;

	void encode(ByteWriter& writer) const
	{
		writer.str(name);
		writer.f64(amount);
	}
	static bool decode(ByteReader& reader, std::uint16_t version, Preset& out) { return reader.str(out.name) && (version < 2 || reader.f64(out.amount)); }
};

struct OldPreset {
	static constexpr std::uint16_t kVersion = 1;
	std::string name;
	bool operator==(const OldPreset&) const = default;
	void encode(ByteWriter& writer) const { writer.str(name); }
	static bool decode(ByteReader& reader, std::uint16_t, OldPreset& out) { return reader.str(out.name); }
};

}  // namespace

TEST(FlatType, AValueSurvivesTheFlatForm)
{
	const FlatTypeOf<Preset> type;
	const Preset preset{"Gläser", 0.25};
	std::uint16_t version = 0;
	const auto back = type.unflatten(type.flatten(&preset), &version);
	ASSERT_TRUE(back.ok()) << back.error().developerMessage();
	EXPECT_EQ(*static_cast<const Preset*>(back.value().get()), preset);
	EXPECT_EQ(version, 2);
}

TEST(FlatType, AnOlderFormIsReadAndANewerOneIsRefused)
{
	const FlatTypeOf<Preset> now;
	const FlatTypeOf<OldPreset> before;
	const OldPreset old{"Glow"};
	const auto upgraded = now.unflatten(before.flatten(&old));
	ASSERT_TRUE(upgraded.ok());
	EXPECT_EQ(*static_cast<const Preset*>(upgraded.value().get()), (Preset{"Glow", 0.5}));

	const Preset preset{"Glow", 1};
	std::uint16_t version = 0;
	const auto refused = before.unflatten(now.flatten(&preset), &version);
	EXPECT_FALSE(refused.ok());
	EXPECT_EQ(refused.error().code(), ErrorCode::Codec);
	EXPECT_EQ(version, 2);
}

TEST(FlatType, EveryDamagedByteAndEveryCutIsRefused)
{
	const FlatTypeOf<Preset> type;
	const Preset preset{"Glow", 0.25};
	const Bytes good = type.flatten(&preset);
	for (std::size_t i = 0; i < good.size(); ++i) {
		Bytes damaged = good;
		damaged[i] ^= 0x10;
		EXPECT_FALSE(type.unflatten(damaged).ok()) << "byte " << i;
		EXPECT_FALSE(type.unflatten(std::span(good).first(i)).ok()) << "length " << i;
	}
}

TEST(FlatType, TypesHaveDifferentKeys)
{
	EXPECT_NE(typeKey<Preset>(), typeKey<OldPreset>());
	EXPECT_EQ(FlatTypeOf<Preset>().key(), typeKey<Preset>());
}
