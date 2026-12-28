// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "../../src/core/JsonValue.hpp"

#include <gtest/gtest.h>

#include <limits>

using namespace ofxgrip;
using Json = nlohmann::json;

TEST(JsonValue, AMemberOfAnotherTypeIsRefusedAndALargeIntegerIsADouble)
{
	Value value;
	for (const char* text : {R"({"red": "x", "green": 0, "blue": 0})", R"({"r": 0, "g": 0, "b": 0, "a": null})", R"({"x": 0, "y": []})", R"({"x": 0, "y": 0, "z": true})"}) {
		EXPECT_FALSE(json::readValue(Json::parse(text), value)) << text;
	}
	ASSERT_TRUE(json::readValue(Json::parse("5000000000"), value));
	EXPECT_EQ(value, Value(5e9));
	ASSERT_TRUE(json::readValue(Json::parse("-2147483648"), value));
	EXPECT_EQ(value, Value(std::numeric_limits<int>::min()));
}
