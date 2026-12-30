// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Mac view over a ViewContent, driven by synthetic events and drawn into a bitmap. This program
// compiles the class without a prefix.
#include <ofxgrip/core/CurveEditor.hpp>
#include <ofxgrip/core/LiveImage.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#import <AppKit/AppKit.h>

#include <gtest/gtest.h>

#include <array>
#include <thread>

using namespace ofxgrip;

namespace {

class Recorder final : public ViewContent {
public:
	void draw(DrawKit& kit) override
	{
		kit.setColor({1, 0, 0, 1});
		kit.rectangle({0, 0}, {size().width, size().height / 2});
		measured = kit.textSize("0.50");
	}
	void mouseDown(const ViewMouse& mouse) override { downs.push_back(mouse); }
	void mouseDragged(const ViewMouse& mouse) override { drags.push_back(mouse); }
	void mouseUp(const ViewMouse& mouse) override { ups.push_back(mouse); }
	bool keyDown(int keySymbol, OverlayModifiers) override
	{
		keys.push_back(keySymbol);
		return takesKeys;
	}
	std::vector<ViewMenuItem> menu(const Point2D&) override { return {{"Off", false, nullptr}, {}, {"On", true, [this] { ++ran; }}}; }
	bool scrolled(const Point2D& position, const Point2D& distance) override
	{
		scrolls.emplace_back(position, distance);
		return true;
	}
	std::string toolTip() const override { return tip; }

	std::vector<std::pair<Point2D, Point2D>> scrolls;
	std::vector<ViewMouse> downs, drags, ups;
	std::vector<int> keys;
	bool takesKeys{true};
	std::string tip;
	Point2D measured;
	int ran{0};
};

class ContentViewTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		[NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
		held = makeContentView(content, {200, 100});
		view = (__bridge NSView*)held.get();
		ASSERT_NE(view, nil);
	}

	static NSEvent* mouse(NSEventType type, NSPoint at, NSEventModifierFlags flags = 0, NSInteger clicks = 1)
	{
		return [NSEvent mouseEventWithType:type location:at modifierFlags:flags timestamp:0 windowNumber:0 context:nil eventNumber:0 clickCount:clicks pressure:1];
	}
	static NSEvent* key(unichar character, NSEventModifierFlags flags = 0, NSString* ignoringModifiers = nil)
	{
		NSString* text = [NSString stringWithCharacters:&character length:1];
		return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:flags timestamp:0 windowNumber:0 context:nil characters:text charactersIgnoringModifiers:ignoringModifiers != nil ? ignoringModifiers : text isARepeat:NO keyCode:0];
	}
	static NSBitmapImageRep* rendered(NSView* target)
	{
		NSBitmapImageRep* image = [target bitmapImageRepForCachingDisplayInRect:target.bounds];
		[target cacheDisplayInRect:target.bounds toBitmapImageRep:image];
		return image;
	}

	std::shared_ptr<Recorder> content{std::make_shared<Recorder>()};
	NativeView held;
	NSView* view{nil};
};

}  // namespace

TEST_F(ContentViewTest, TheContentTakesTheViewsSize)
{
	EXPECT_EQ(content->size(), (WindowSize{200, 100}));
	[view setFrameSize:NSMakeSize(320, 240)];
	EXPECT_EQ(content->size(), (WindowSize{320, 240}));
}

TEST_F(ContentViewTest, TheOriginIsAtTheLowerLeft)
{
	NSBitmapImageRep* image = rendered(view);
	// A bitmap's row 0 is the top.
	NSColor* top = [image colorAtX:image.pixelsWide / 2 y:image.pixelsHigh / 4];
	NSColor* bottom = [image colorAtX:image.pixelsWide / 2 y:image.pixelsHigh * 3 / 4];
	EXPECT_LT(top.alphaComponent, 0.1);
	EXPECT_GT(bottom.alphaComponent, 0.9);
	EXPECT_GT([bottom colorUsingColorSpace:NSColorSpace.sRGBColorSpace].redComponent, 0.9);
	EXPECT_GT(content->measured.x, 10);
	EXPECT_GT(content->measured.y, 5);
}

TEST_F(ContentViewTest, MouseEventsCarryThePositionTheModifiersAndTheClicks)
{
	[view mouseDown:mouse(NSEventTypeLeftMouseDown, NSMakePoint(30, 40), NSEventModifierFlagOption | NSEventModifierFlagCommand, 2)];
	[view mouseDragged:mouse(NSEventTypeLeftMouseDragged, NSMakePoint(50, 60), NSEventModifierFlagShift)];
	[view mouseUp:mouse(NSEventTypeLeftMouseUp, NSMakePoint(50, 60), NSEventModifierFlagControl)];
	ASSERT_EQ(content->downs.size(), 1u);
	EXPECT_EQ(content->downs[0].position, (Point2D{30, 40}));
	EXPECT_EQ(content->downs[0].clicks, 2);
	EXPECT_TRUE(content->downs[0].modifiers.has(OverlayModifier::Alt));
	EXPECT_TRUE(content->downs[0].modifiers.has(OverlayModifier::Command));
	ASSERT_EQ(content->drags.size(), 1u);
	EXPECT_TRUE(content->drags[0].modifiers.has(OverlayModifier::Shift));
	ASSERT_EQ(content->ups.size(), 1u);
	EXPECT_TRUE(content->ups[0].modifiers.has(OverlayModifier::Control));
}

TEST_F(ContentViewTest, TheDeleteKeysArriveAsKeySymbols)
{
	[view keyDown:key(NSDeleteCharacter)];
	[view keyDown:key(NSDeleteFunctionKey)];
	[view keyDown:key('a')];
	EXPECT_EQ(content->keys, (std::vector<int>{kOverlayKeyBackSpace, kOverlayKeyDelete, 'a'}));
}

TEST_F(ContentViewTest, TheFunctionKeysArriveAsKeySymbols)
{
	for (const unichar character : {static_cast<unichar>('\t'), static_cast<unichar>('\r'), static_cast<unichar>(0x1B), static_cast<unichar>(NSHomeFunctionKey), static_cast<unichar>(NSLeftArrowFunctionKey),
	                                static_cast<unichar>(NSUpArrowFunctionKey), static_cast<unichar>(NSRightArrowFunctionKey), static_cast<unichar>(NSDownArrowFunctionKey),
	                                static_cast<unichar>(NSPageUpFunctionKey), static_cast<unichar>(NSPageDownFunctionKey), static_cast<unichar>(NSEndFunctionKey)}) {
		[view keyDown:key(character)];
	}
	EXPECT_EQ(content->keys, (std::vector<int>{kOverlayKeyTab, kOverlayKeyReturn, kOverlayKeyEscape, kOverlayKeyHome, kOverlayKeyLeft, kOverlayKeyUp, kOverlayKeyRight, kOverlayKeyDown, kOverlayKeyPageUp, kOverlayKeyPageDown, kOverlayKeyEnd}));
}

TEST_F(ContentViewTest, AScrollCarriesItsDistanceInPoints)
{
	const auto scroll = [&](CGScrollEventUnit unit, int32_t y, int32_t x) {
		CGEventRef event = CGEventCreateScrollWheelEvent(nullptr, unit, 2, y, x);
		[view scrollWheel:[NSEvent eventWithCGEvent:event]];
		CFRelease(event);
	};
	scroll(kCGScrollEventUnitPixel, 30, -7);
	scroll(kCGScrollEventUnitLine, -2, 0);
	ASSERT_EQ(content->scrolls.size(), 2u);
	EXPECT_EQ(content->scrolls[0].second, (Point2D{-7, 30}));
	EXPECT_LT(content->scrolls[1].second.y, -10);
}

TEST_F(ContentViewTest, ACommandKeyReachesTheContentBeforeTheHostsMenu)
{
	NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 200, 100) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];
	window.releasedWhenClosed = NO;
	NSTextField* field = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 50, 20)];
	[window.contentView addSubview:view];
	[window.contentView addSubview:field];
	// Before the first click the window itself has the keyboard.
	EXPECT_TRUE([window performKeyEquivalent:key('z', NSEventModifierFlagCommand)]);
	// A Cyrillic layout gives the Latin letter with Command only.
	[window makeFirstResponder:view];
	EXPECT_TRUE([window performKeyEquivalent:key('z', NSEventModifierFlagCommand, @"\u044F")]);
	EXPECT_EQ(content->keys, (std::vector<int>{'z', 'z'}));
	// A plain key arrives through keyDown.
	EXPECT_FALSE([window performKeyEquivalent:key('z')]);
	EXPECT_EQ(content->keys.size(), 2u);
	// A key the content leaves goes on to the menu.
	content->takesKeys = false;
	EXPECT_FALSE([window performKeyEquivalent:key('s', NSEventModifierFlagCommand)]);
	EXPECT_EQ(content->keys.size(), 3u);
	// The view that has the keyboard keeps its keys.
	content->takesKeys = true;
	[window makeFirstResponder:field];
	[window performKeyEquivalent:key('z', NSEventModifierFlagCommand)];
	EXPECT_EQ(content->keys.size(), 3u);
}

TEST_F(ContentViewTest, AClickTakesTheKeyboardFromTheHost)
{
	EXPECT_TRUE(view.acceptsFirstResponder);
	EXPECT_TRUE(view.needsPanelToBecomeKey);
	EXPECT_TRUE([view acceptsFirstMouse:nil]);
}

TEST_F(ContentViewTest, TheMenuKeepsDisabledRowsAndRunsTheOthers)
{
	NSMenu* menu = [view menuForEvent:mouse(NSEventTypeRightMouseDown, NSMakePoint(1, 1))];
	ASSERT_EQ(menu.numberOfItems, 3);
	[menu update];
	EXPECT_FALSE([menu itemAtIndex:0].enabled);
	EXPECT_TRUE([menu itemAtIndex:1].separatorItem);
	EXPECT_TRUE([menu itemAtIndex:2].enabled);
	[menu performActionForItemAtIndex:2];
	EXPECT_EQ(content->ran, 1);
}

TEST_F(ContentViewTest, TheToolTipFollowsEachDraw)
{
	content->tip = "0.50, 0.50";
	rendered(view);
	EXPECT_TRUE([view.toolTip isEqualToString:@"0.50, 0.50"]);
	content->tip.clear();
	rendered(view);
	EXPECT_EQ(view.toolTip, nil);
}

TEST_F(ContentViewTest, TheContentOutlivesTheViewSafely)
{
	@autoreleasepool {
		view = nil;
		held.reset();
	}
	ASSERT_TRUE(content->invalidate);
	content->invalidate();
}

TEST_F(ContentViewTest, NoViewIsMadeWithoutAContentOrOffTheMainThread)
{
	EXPECT_EQ(makeContentView(nullptr, {10, 10}), nullptr);
	NativeView other;
	std::thread([&] { other = makeContentView(content, {10, 10}); }).join();
	EXPECT_EQ(other, nullptr);
}

TEST_F(ContentViewTest, ACurveIsEditedThroughTheView)
{
	const auto editor = std::make_shared<CurveEditor>();
	const NativeView wrapped = makeContentView(editor, {208, 108});
	NSView* strip = (__bridge NSView*)wrapped.get();
	ASSERT_NE(strip, nil);
	int commits = 0;
	editor->onCommit = [&](const CurveData&) { ++commits; };
	const Point2D at = editor->viewPoint({0.25, 0.75});
	[strip mouseDown:mouse(NSEventTypeLeftMouseDown, NSMakePoint(at.x, at.y))];
	[strip mouseUp:mouse(NSEventTypeLeftMouseUp, NSMakePoint(at.x, at.y))];
	EXPECT_EQ(editor->curve().points().size(), 3u);
	EXPECT_EQ(commits, 1);
	// The unselected end point is a white disc on the strip's dark base.
	NSBitmapImageRep* image = rendered(strip);
	const double scale = static_cast<double>(image.pixelsWide) / 208;
	const Point2D end = editor->viewPoint({0, 0});
	NSColor* disc = [[image colorAtX:static_cast<NSInteger>(end.x * scale) y:static_cast<NSInteger>((108 - end.y) * scale)] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
	EXPECT_GT(disc.greenComponent, 0.9);
	if (const char* path = std::getenv("OFXGRIP_TEST_VIEW_PNG")) {
		[[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[NSString stringWithUTF8String:path] atomically:YES];
	}
}

// ---- Live images --------------------------------------------------------------------------------

namespace {

/*! A 2 by 2 image: red and green in the bottom row, blue and clear in the top one. */
ImageBuffer fourPixels()
{
	ImageDesc desc;
	desc.bounds = {0, 0, 2, 2};
	desc.depth = BitDepth::UInt8;
	ImageBuffer buffer(desc);
	const ImageView view = buffer.view();
	const auto set = [&](int x, int y, std::array<std::uint8_t, 4> color) { std::copy(color.begin(), color.end(), view.pixel(x, y)); };
	set(0, 0, {255, 0, 0, 255});
	set(1, 0, {0, 255, 0, 255});
	set(0, 1, {0, 0, 255, 255});
	set(1, 1, {0, 0, 0, 0});
	return buffer;
}

/*! Runs everything the main queue holds now. The queue keeps its order, so all of it ran when the
    last block did, however busy the machine is. */
void runMainQueue()
{
	__block bool ran = false;
	dispatch_async(dispatch_get_main_queue(), ^{ ran = true; });
	NSDate* limit = [NSDate dateWithTimeIntervalSinceNow:60];
	while (!ran && limit.timeIntervalSinceNow > 0) {
		[NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
	}
	EXPECT_TRUE(ran) << "The main queue did not run";
}

class LiveImageViewTest : public ContentViewTest {
protected:
	void SetUp() override
	{
		ContentViewTest::SetUp();
		live = std::make_shared<LiveImageView>(feed, LiveImageStyle{{}, false, false});
		held = makeContentView(live, {112, 112});
		view = (__bridge NSView*)held.get();
		window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 112, 112) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];
		window.releasedWhenClosed = NO;
	}

	std::shared_ptr<LiveImageFeed> feed{std::make_shared<LiveImageFeed>(1)};
	std::shared_ptr<LiveImageView> live;
	NSWindow* window{nil};
};

}  // namespace

TEST_F(LiveImageViewTest, TheFeedIsWatchedWhileTheViewIsInAWindow)
{
	const ImageBuffer image = fourPixels();
	EXPECT_FALSE(feed->publish(0, image.view()));
	[window.contentView addSubview:view];
	EXPECT_TRUE(feed->watched());
	EXPECT_TRUE(feed->publish(0, image.view()));
	[view removeFromSuperview];
	EXPECT_FALSE(feed->watched());
	EXPECT_FALSE(feed->publish(0, image.view()));
}

TEST_F(LiveImageViewTest, TheFirstRowIsAtTheBottom)
{
	[window.contentView addSubview:view];
	const ImageBuffer image = fourPixels();
	ASSERT_TRUE(feed->publish(0, image.view()));
	NSBitmapImageRep* drawn = rendered(view);
	const auto at = [&](int xQuarter, int yQuarterFromTop) {
		return [[drawn colorAtX:drawn.pixelsWide * xQuarter / 4 y:drawn.pixelsHigh * yQuarterFromTop / 4] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
	};
	EXPECT_GT(at(1, 3).redComponent, 0.8);
	EXPECT_LT(at(1, 3).blueComponent, 0.3);
	EXPECT_GT(at(3, 3).greenComponent, 0.8);
	EXPECT_GT(at(1, 1).blueComponent, 0.8);
	EXPECT_LT(at(3, 1).blueComponent, 0.3);
}

TEST_F(LiveImageViewTest, ManyPublishesFromARenderThreadAskForOneRedrawOnTheMainThread)
{
	[window.contentView addSubview:view];
	runMainQueue();
	int redraws = 0;
	bool onMain = true;
	live->invalidate = [&] {
		++redraws;
		onMain = onMain && NSThread.isMainThread;
	};
	const ImageBuffer image = fourPixels();
	std::thread([&] {
		for (int i = 0; i < 50; ++i) {
			EXPECT_TRUE(feed->publish(0, image.view()));
		}
	}).join();
	EXPECT_EQ(redraws, 0);
	runMainQueue();
	EXPECT_EQ(redraws, 1);
	EXPECT_TRUE(onMain);
	EXPECT_TRUE(feed->publish(0, image.view()));
	runMainQueue();
	EXPECT_EQ(redraws, 2);
}

TEST_F(LiveImageViewTest, AViewThatGoesAwayBeforeItsRedrawIsSafe)
{
	[window.contentView addSubview:view];
	const ImageBuffer image = fourPixels();
	ASSERT_TRUE(feed->publish(0, image.view()));
	[view removeFromSuperview];
	view = nil;
	held.reset();
	live.reset();
	runMainQueue();
	EXPECT_FALSE(feed->watched());
}
