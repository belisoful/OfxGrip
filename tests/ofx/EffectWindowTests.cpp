// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The window of a native effect. `tests/core/NativeWindowTests.cpp` covers `InstanceWindow` through
// the adapter's extension.
#include <ofxgrip/ofx/features/EffectWindow.hpp>

#include "FeatureRig.hpp"

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

EffectWindow* gWindow = nullptr;
WindowRequest gRequest;
int gOpen = 0;

class FakeWindow final : public NativeWindow {
public:
	FakeWindow() { ++gOpen; }
	~FakeWindow() override { --gOpen; }
	void show() override {}
	void* parentView() const noexcept override { return nullptr; }
	void setContent(NativeView) override {}
};

class EffectWindowTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		gRequest = {};
		setNativeWindowFactory([](const WindowRequest& request, std::function<void()>) -> std::unique_ptr<NativeWindow> {
			gRequest = request;
			return std::make_unique<FakeWindow>();
		});
	}
	void TearDown() override { setNativeWindowFactory(nullptr); }
	NativeRig rig{[](ContextDescriptor& context) { gWindow = &context.add<EffectWindow>(); }};
};

}  // namespace

TEST_F(EffectWindowTest, TakesTheEffectsNameUnlessItHasATitle)
{
	ASSERT_TRUE(gWindow->present({200, 100}).ok());
	EXPECT_EQ(gRequest.title, rig.host.descriptorProps()->getString(kOfxPropLabel));
	EXPECT_FALSE(gRequest.title.empty());
	EXPECT_EQ(gRequest.size, (WindowSize{200, 100}));
	EXPECT_TRUE(gWindow->close());
	gWindow->title = "Wheel";
	ASSERT_TRUE(gWindow->present({200, 100}).ok());
	EXPECT_EQ(gRequest.title, "Wheel");
}

TEST_F(EffectWindowTest, ClosesWithItsInstance)
{
	ASSERT_TRUE(gWindow->present({200, 100}).ok());
	EXPECT_EQ(gOpen, 1);
	rig.instance.reset();
	EXPECT_EQ(gOpen, 0);
}
