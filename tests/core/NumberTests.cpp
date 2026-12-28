// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Number.hpp>
#include <ofxgrip/core/Value.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>

using namespace ofxgrip;

TEST(Number, ATextIsReadWholeOrNotAtAll)
{
	double value = 7;
	for (const char* text : {"", " 1", "\t1", "1 ", "1,5", "1.5x", "x"}) {
		EXPECT_FALSE(parseNumber(text, value)) << text;
	}
	EXPECT_EQ(value, 7);
	ASSERT_TRUE(parseNumber("-1.5e3", value));
	EXPECT_EQ(value, -1500);
	EXPECT_FALSE(parseNumber(std::string_view("1\0", 2), value));
	ASSERT_TRUE(parseNumber("nan", value));
	EXPECT_TRUE(std::isnan(value));
}

TEST(Number, TextIsTheSameInEveryLocale)
{
	const ofxgrip::testing::GermanNumbers german;
	if (!german.active()) {
		GTEST_SKIP() << "no German locale";
	}
	double value = 0;
	ASSERT_TRUE(parseNumber("0.5", value));
	EXPECT_EQ(value, 0.5);
	EXPECT_EQ(fixedNumber(0.125, 2), "0.12");
	EXPECT_EQ(fixedNumber(-1.5, 0), "-2");
	EXPECT_EQ(fixedNumber(std::numeric_limits<double>::max(), 2).size(), 312u);
	EXPECT_EQ(Value(0.5).toString(), "0.5");
}

TEST(Number, AnIntegerIsClampedToItsType)
{
	EXPECT_EQ(integerFrom<int>(2.9), 2);
	EXPECT_EQ(integerFrom<int>(-2.9), -2);
	EXPECT_EQ(integerFrom<int>(1e300), std::numeric_limits<int>::max());
	EXPECT_EQ(integerFrom<int>(-std::numeric_limits<double>::infinity()), std::numeric_limits<int>::min());
	EXPECT_EQ(integerFrom<int>(std::numeric_limits<double>::quiet_NaN()), 0);
	EXPECT_EQ(integerFrom<std::int64_t>(9223372036854775808.0), std::numeric_limits<std::int64_t>::max());
	EXPECT_EQ(integerFrom<std::int64_t>(-9223372036854775808.0), std::numeric_limits<std::int64_t>::min());
	EXPECT_EQ(integerFrom<std::uint64_t>(1e300), std::numeric_limits<std::uint64_t>::max());
	EXPECT_EQ(integerFrom<unsigned>(-0.5), 0u);
}
