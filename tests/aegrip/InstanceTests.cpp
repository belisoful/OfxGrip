// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Sample.hpp"

#include <gtest/gtest.h>

#include <thread>

using namespace sample;

namespace {

/*! `Note` as a later release writes it. */
struct NewerNote {
	static constexpr std::uint16_t kVersion = 2;
	std::string text;
	int size{12};
	bool operator==(const NewerNote&) const = default;
	void encode(ByteWriter& writer) const
	{
		writer.str(text);
		writer.i32(size);
	}
	static bool decode(ByteReader& reader, std::uint16_t version, NewerNote& out) { return reader.str(out.text) && (version < 2 || reader.i32(out.size)); }
};

std::shared_ptr<const ofxgrip::FlatType> noteType()
{
	return std::make_shared<ofxgrip::FlatTypeOf<Note>>();
}

}  // namespace

TEST(Instance, TheDataAndTheIdentifierSurviveTheFlatForm)
{
	Instance instance = Instance::create(noteType());
	EXPECT_EQ(instance.data<Note>().text, "new");
	EXPECT_FALSE(instance.storedVersion());
	instance.edit<Note>().text = "kept";
	Error problem;
	const Instance back = Instance::restore(instance.flatten(), noteType(), &problem);
	EXPECT_TRUE(problem.ok());
	EXPECT_EQ(back.id(), instance.id());
	EXPECT_EQ(back.data<Note>().text, "kept");
	EXPECT_EQ(back.storedVersion(), 1);
}

TEST(Instance, DamagedDataGivesANewInstanceAndAReason)
{
	const Instance instance = Instance::create(noteType());
	Bytes bytes = instance.flatten();
	bytes.resize(bytes.size() / 2);
	Error problem;
	const Instance back = Instance::restore(bytes, noteType(), &problem);
	EXPECT_FALSE(problem.ok());
	EXPECT_NE(back.id(), instance.id());
	EXPECT_EQ(back.data<Note>().text, "new");
	EXPECT_FALSE(Instance::restore({}, noteType()).id().empty());
	EXPECT_EQ(back.flatten(), bytes) << "until the first edit";
	EXPECT_EQ(Instance::restore(bytes, noteType()).id(), back.id()) << "every opening finds the same effect";
	Instance edited = Instance::restore(bytes, noteType());
	edited.edit<Note>().text = "changed";
	EXPECT_EQ(Instance::restore(edited.flatten(), noteType()).data<Note>().text, "changed");
}

TEST(Instance, DataOfANewerVersionSurvivesUntilItIsEdited)
{
	const auto newer = std::make_shared<ofxgrip::FlatTypeOf<NewerNote>>();
	Instance written = Instance::create(newer);
	written.edit<NewerNote>() = {"future", 40};
	const Bytes bytes = written.flatten();

	Error problem;
	Instance old = Instance::restore(bytes, noteType(), &problem);
	EXPECT_FALSE(problem.ok());
	EXPECT_EQ(old.data<Note>().text, "new");
	EXPECT_EQ(old.flatten(), bytes);
	EXPECT_EQ(Instance::restore(old.flatten(), newer).data<NewerNote>().size, 40);

	old.edit<Note>().text = "changed";
	EXPECT_EQ(Instance::restore(old.flatten(), noteType()).data<Note>().text, "changed");
}

TEST(Instance, AnEffectWithoutDataKeepsStoredData)
{
	Instance written = Instance::create(noteType());
	written.edit<Note>().text = "kept";
	const Instance without = Instance::restore(written.flatten(), nullptr);
	EXPECT_EQ(without.id(), written.id());
	EXPECT_EQ(Instance::restore(without.flatten(), noteType()).data<Note>().text, "kept");
	EXPECT_THROW((void)without.data<Note>(), OfxGripException);
	EXPECT_EQ(Instance::create(nullptr).share(), nullptr);
}

TEST(Instance, AnotherTypeThrows)
{
	Instance instance = Instance::create(noteType());
	EXPECT_THROW((void)instance.data<Gradient>(), OfxGripException);
	EXPECT_THROW((void)instance.edit<Gradient>(), OfxGripException);
}

TEST(Instance, AnEditLeavesSharedDataAlone)
{
	Instance instance = Instance::create(noteType());
	std::vector<std::shared_ptr<const void>> shared(4);
	std::vector<std::thread> renders;
	for (auto& slot : shared) {
		renders.emplace_back([&slot, &instance] { slot = std::as_const(instance).share(); });
	}
	for (std::thread& render : renders) {
		render.join();
	}
	instance.edit<Note>().text = "changed";
	EXPECT_EQ(instance.data<Note>().text, "changed");
	for (const auto& slot : shared) {
		EXPECT_EQ(static_cast<const Note*>(slot.get())->text, "new");
	}
}

TEST(Instance, ADuplicateTakesItsOwnIdentifierOnce)
{
	const Instance source = Instance::create(noteType());
	Instance duplicate = Instance::restore(source.flatten(), noteType());
	EXPECT_EQ(duplicate.id(), source.id());
	duplicate.takeOwnId();
	const std::string own = duplicate.id();
	EXPECT_NE(own, source.id());
	duplicate.takeOwnId();
	EXPECT_EQ(duplicate.id(), own);

	Instance known = Instance::restore(source.flatten(), noteType());
	EXPECT_FALSE(known.ownsId());
	known.confirmId();
	known.takeOwnId();
	EXPECT_EQ(known.id(), source.id()) << "the identifier was already this effect's own";
}
