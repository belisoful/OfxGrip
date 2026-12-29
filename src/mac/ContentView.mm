// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Mac view that shows a ViewContent. The one class here compiles into each bundle under the
// bundle's prefix, because every bundle in a host shares one Objective-C class table.
#include "OfxGripClassNames.h"

#include <ofxgrip/core/ViewContent.hpp>

#import <AppKit/AppKit.h>

#include <memory>
#include <utility>
#include <vector>

#if !__has_feature(objc_arc)
#error "A Mac class source is compiled with -fobjc-arc"
#endif

using namespace ofxgrip;

namespace {

/*! Draws into the view's current graphics context. */
class ViewDrawKit final : public DrawKit {
public:
	ViewDrawKit() : context_(NSGraphicsContext.currentContext.CGContext)
	{
		CGContextSetLineJoin(context_, kCGLineJoinRound);
	}

	OverlayColor standardColor(OverlayColorRole role) override
	{
		switch (role) {
		case OverlayColorRole::Background: return components(NSColor.windowBackgroundColor);
		case OverlayColorRole::Active:
		case OverlayColorRole::Selected: return components(NSColor.controlAccentColor);
		case OverlayColorRole::Deselected: return components(NSColor.secondaryLabelColor);
		case OverlayColorRole::MarqueeForeground: return {1, 1, 1, 1};
		case OverlayColorRole::MarqueeBackground: return {0, 0, 0, 0.5f};
		case OverlayColorRole::Text: return components(NSColor.labelColor);
		}
		return {};
	}
	void setColor(const OverlayColor& c) override
	{
		color_ = [NSColor colorWithSRGBRed:c.r green:c.g blue:c.b alpha:c.a];
		CGContextSetFillColorWithColor(context_, color_.CGColor);
		CGContextSetStrokeColorWithColor(context_, color_.CGColor);
	}
	void setLineWidth(float width) override { CGContextSetLineWidth(context_, width > 0 ? width : 1); }
	void setStipple(OverlayStipple pattern) override
	{
		std::vector<CGFloat> lengths;
		switch (pattern) {
		case OverlayStipple::Solid: break;
		case OverlayStipple::Dot: lengths = {2, 2}; break;
		case OverlayStipple::Dash: lengths = {4, 4}; break;
		case OverlayStipple::AltDash: lengths = {8, 4}; break;
		case OverlayStipple::DotDash: lengths = {2, 2, 6, 2}; break;
		}
		CGContextSetLineDash(context_, 0, lengths.empty() ? nullptr : lengths.data(), lengths.size());
	}
	void lines(const std::vector<Point2D>& points) override
	{
		for (std::size_t i = 0; i + 1 < points.size(); i += 2) {
			CGContextMoveToPoint(context_, points[i].x, points[i].y);
			CGContextAddLineToPoint(context_, points[i + 1].x, points[i + 1].y);
		}
		CGContextStrokePath(context_);
	}
	void lineStrip(const std::vector<Point2D>& points) override
	{
		trace(points);
		CGContextStrokePath(context_);
	}
	void lineLoop(const std::vector<Point2D>& points) override
	{
		trace(points);
		if (!points.empty()) {
			CGContextClosePath(context_);
		}
		CGContextStrokePath(context_);
	}
	void rectangle(const Point2D& a, const Point2D& b) override { CGContextFillRect(context_, spanning(a, b)); }
	void polygon(const std::vector<Point2D>& points) override
	{
		trace(points);
		CGContextFillPath(context_);
	}
	void ellipse(const Point2D& a, const Point2D& b) override { CGContextStrokeEllipseInRect(context_, spanning(a, b)); }
	void text(const std::string& utf8, const Point2D& position, OverlayTextAlign align) override
	{
		const Point2D size = textSize(utf8);
		Point2D origin = position;
		switch (align) {
		case OverlayTextAlign::LeftBottom: break;
		case OverlayTextAlign::CenterBottom: origin.x -= size.x / 2; break;
		case OverlayTextAlign::RightBottom: origin.x -= size.x; break;
		case OverlayTextAlign::LeftTop: origin.y -= size.y; break;
		case OverlayTextAlign::CenterTop: origin = {origin.x - size.x / 2, origin.y - size.y}; break;
		case OverlayTextAlign::RightTop: origin = {origin.x - size.x, origin.y - size.y}; break;
		case OverlayTextAlign::Center: origin = {origin.x - size.x / 2, origin.y - size.y / 2}; break;
		}
		[string(utf8) drawAtPoint:NSMakePoint(origin.x, origin.y) withAttributes:@{NSFontAttributeName : font(), NSForegroundColorAttributeName : color_}];
	}
	Point2D textSize(const std::string& utf8) override
	{
		const NSSize size = [string(utf8) sizeWithAttributes:@{NSFontAttributeName : font()}];
		return {size.width, size.height};
	}

	void image(const ImageView& image, const Point2D& a, const Point2D& b) override
	{
		if (!image.valid() || image.desc.components != Components::RGBA || image.desc.depth != BitDepth::UInt8 || image.rowBytes <= 0) {
			return;
		}
		const auto width = static_cast<std::size_t>(image.desc.bounds.width());
		const auto height = static_cast<std::size_t>(image.desc.bounds.height());
		const auto rowBytes = static_cast<std::size_t>(image.rowBytes);
		CFDataRef bytes = CFDataCreate(kCFAllocatorDefault, image.data, static_cast<CFIndex>(rowBytes * (height - 1) + width * 4));
		CGDataProviderRef provider = CGDataProviderCreateWithCFData(bytes);
		CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
		CGImageRef drawn = CGImageCreate(width, height, 8, 32, rowBytes, space, static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast), provider, nullptr, true, kCGRenderingIntentDefault);
		// The first row is the bottom one, and CGContextDrawImage puts it at the top.
		const CGRect rect = spanning(a, b);
		CGContextSaveGState(context_);
		CGContextTranslateCTM(context_, 0, CGRectGetMinY(rect) + CGRectGetMaxY(rect));
		CGContextScaleCTM(context_, 1, -1);
		CGContextDrawImage(context_, rect, drawn);
		CGContextRestoreGState(context_);
		CGImageRelease(drawn);
		CGColorSpaceRelease(space);
		CGDataProviderRelease(provider);
		CFRelease(bytes);
	}

private:
	static NSFont* font() { return [NSFont systemFontOfSize:9.5]; }
	static NSString* string(const std::string& utf8)
	{
		NSString* text = [NSString stringWithUTF8String:utf8.c_str()];
		return text != nil ? text : @"";
	}
	static OverlayColor components(NSColor* color)
	{
		NSColor* rgb = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
		if (rgb == nil) {
			return {};
		}
		return {static_cast<float>(rgb.redComponent), static_cast<float>(rgb.greenComponent), static_cast<float>(rgb.blueComponent), static_cast<float>(rgb.alphaComponent)};
	}
	static CGRect spanning(const Point2D& a, const Point2D& b) { return CGRectStandardize(CGRectMake(a.x, a.y, b.x - a.x, b.y - a.y)); }
	void trace(const std::vector<Point2D>& points)
	{
		for (std::size_t i = 0; i < points.size(); ++i) {
			if (i == 0) {
				CGContextMoveToPoint(context_, points[i].x, points[i].y);
			} else {
				CGContextAddLineToPoint(context_, points[i].x, points[i].y);
			}
		}
	}

	CGContextRef context_;
	NSColor* color_{NSColor.whiteColor};
};

OverlayModifiers modifiersOf(NSEvent* event)
{
	const NSEventModifierFlags flags = event.modifierFlags;
	OverlayModifiers modifiers;
	modifiers.set(OverlayModifier::Shift, (flags & NSEventModifierFlagShift) != 0);
	modifiers.set(OverlayModifier::Control, (flags & NSEventModifierFlagControl) != 0);
	modifiers.set(OverlayModifier::Alt, (flags & NSEventModifierFlagOption) != 0);
	modifiers.set(OverlayModifier::Command, (flags & NSEventModifierFlagCommand) != 0);
	return modifiers;
}

/*! The OpenFX symbol of a key event's text, or 0. */
int symbolOf(NSString* characters)
{
	if (characters.length == 0) {
		return 0;
	}
	const unichar character = [characters characterAtIndex:0];
	switch (character) {
	case NSDeleteCharacter: return kOverlayKeyBackSpace;
	case NSDeleteFunctionKey: return kOverlayKeyDelete;
	case NSTabCharacter:
	case NSBackTabCharacter: return kOverlayKeyTab;
	case NSCarriageReturnCharacter:
	case NSEnterCharacter: return kOverlayKeyReturn;
	case 0x1B: return kOverlayKeyEscape;
	case NSHomeFunctionKey: return kOverlayKeyHome;
	case NSLeftArrowFunctionKey: return kOverlayKeyLeft;
	case NSUpArrowFunctionKey: return kOverlayKeyUp;
	case NSRightArrowFunctionKey: return kOverlayKeyRight;
	case NSDownArrowFunctionKey: return kOverlayKeyDown;
	case NSPageUpFunctionKey: return kOverlayKeyPageUp;
	case NSPageDownFunctionKey: return kOverlayKeyPageDown;
	case NSEndFunctionKey: return kOverlayKeyEnd;
	default: return static_cast<int>(character);
	}
}

}  // namespace

@interface OGContentView : NSView
@end

// An event's handler can close the window and drop the view, so each method below holds the content
// in a local copy while it runs.
@implementation OGContentView {
	std::shared_ptr<ViewContent> _content;
	NSTrackingArea* _tracking;
}

/*! Takes the content, a `const std::shared_ptr<ViewContent>*`. `makeAppKitView` calls it by name. */
- (void)ofxgripAdoptContent:(const void*)content
{
	_content = *static_cast<const std::shared_ptr<ViewContent>*>(content);
	__weak NSView* view = self;
	_content->invalidate = [view] { view.needsDisplay = YES; };
	_content->setSize({self.bounds.size.width, self.bounds.size.height});
}

- (void)setFrameSize:(NSSize)size
{
	[super setFrameSize:size];
	if (_content) {
		_content->setSize({size.width, size.height});
	}
}

- (void)viewDidMoveToWindow
{
	[super viewDidMoveToWindow];
	if (const std::shared_ptr<ViewContent> content = _content) {
		content->movedToWindow(self.window != nil);
	}
}

- (void)drawRect:(NSRect)dirtyRect
{
	(void)dirtyRect;
	if (!_content) {
		return;
	}
	ViewDrawKit kit;
	_content->draw(kit);
	const std::string tip = _content->toolTip();
	self.toolTip = tip.empty() ? nil : [NSString stringWithUTF8String:tip.c_str()];
}

- (BOOL)acceptsFirstResponder
{
	return YES;
}

/*! The first click on the panel edits; it does not only bring the panel forward. */
- (BOOL)acceptsFirstMouse:(NSEvent*)event
{
	(void)event;
	return YES;
}

/*! The view takes the keyboard once clicked. Otherwise the Delete key meant for a selected point
    would reach the host and delete the user's clip or node. */
- (BOOL)needsPanelToBecomeKey
{
	return YES;
}

- (ViewMouse)mouseOf:(NSEvent*)event clicks:(int)clicks
{
	const NSPoint at = [self convertPoint:event.locationInWindow fromView:nil];
	return {{at.x, at.y}, modifiersOf(event), clicks};
}

- (void)mouseDown:(NSEvent*)event
{
	[self.window makeFirstResponder:self];
	if (const std::shared_ptr<ViewContent> content = _content) {
		content->mouseDown([self mouseOf:event clicks:static_cast<int>(event.clickCount)]);
	}
}

- (void)mouseDragged:(NSEvent*)event
{
	if (const std::shared_ptr<ViewContent> content = _content) {
		content->mouseDragged([self mouseOf:event clicks:1]);
	}
}

- (void)mouseUp:(NSEvent*)event
{
	if (const std::shared_ptr<ViewContent> content = _content) {
		content->mouseUp([self mouseOf:event clicks:static_cast<int>(event.clickCount)]);
	}
}

- (void)mouseMoved:(NSEvent*)event
{
	if (const std::shared_ptr<ViewContent> content = _content) {
		content->mouseMoved([self mouseOf:event clicks:0]);
	}
}

- (void)mouseExited:(NSEvent*)event
{
	(void)event;
	if (const std::shared_ptr<ViewContent> content = _content) {
		content->mouseExited();
	}
}

- (void)scrollWheel:(NSEvent*)event
{
	// A wheel with steps counts lines.
	constexpr CGFloat line = 16;
	const CGFloat unit = event.hasPreciseScrollingDeltas ? 1 : line;
	const std::shared_ptr<ViewContent> content = _content;
	if (!content || !content->scrolled([self mouseOf:event clicks:0].position, {event.scrollingDeltaX * unit, event.scrollingDeltaY * unit})) {
		[super scrollWheel:event];
	}
}

- (void)updateTrackingAreas
{
	[super updateTrackingAreas];
	if (_tracking != nil) {
		[self removeTrackingArea:_tracking];
	}
	const NSTrackingAreaOptions options = NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp | NSTrackingInVisibleRect;
	_tracking = [[NSTrackingArea alloc] initWithRect:self.bounds options:options owner:self userInfo:nil];
	[self addTrackingArea:_tracking];
}

- (void)keyDown:(NSEvent*)event
{
	const std::shared_ptr<ViewContent> content = _content;
	const int symbol = symbolOf(event.charactersIgnoringModifiers);
	if (content && symbol != 0 && content->keyDown(symbol, modifiersOf(event))) {
		return;
	}
	[super keyDown:event];
}

/*! A key with Command goes to the key window's views first and then to the host's menu, so the
    content is asked here. Another view with the keyboard, such as a text field, keeps its keys. */
- (BOOL)performKeyEquivalent:(NSEvent*)event
{
	const std::shared_ptr<ViewContent> content = _content;
	NSResponder* responder = self.window.firstResponder;
	if (content && event.type == NSEventTypeKeyDown && (event.modifierFlags & NSEventModifierFlagCommand) != 0 && (responder == self || responder == self.window)) {
		// `characters` holds the letter of the layout's Command table, which a Cyrillic layout has too.
		if (const int symbol = symbolOf(event.characters); symbol != 0 && content->keyDown(symbol, modifiersOf(event))) {
			return YES;
		}
	}
	return [super performKeyEquivalent:event];
}

- (NSMenu*)menuForEvent:(NSEvent*)event
{
	const std::shared_ptr<ViewContent> content = _content;
	if (!content) {
		return nil;
	}
	const std::vector<ViewMenuItem> rows = content->menu([self mouseOf:event clicks:1].position);
	if (rows.empty()) {
		return nil;
	}
	NSMenu* menu = [[NSMenu alloc] initWithTitle:@""];
	menu.autoenablesItems = NO;
	for (const ViewMenuItem& row : rows) {
		if (row.title.empty()) {
			[menu addItem:NSMenuItem.separatorItem];
			continue;
		}
		NSString* title = [NSString stringWithUTF8String:row.title.c_str()];
		NSMenuItem* item = [menu addItemWithTitle:title != nil ? title : @"" action:@selector(ofxgripRunMenuItem:) keyEquivalent:@""];
		item.target = self;
		item.enabled = row.enabled;
		const std::function<void()> action = row.action;
		// The block keeps the content the action works on.
		item.representedObject = ^{
			if (content && action) {
				action();
			}
		};
	}
	return menu;
}

- (void)ofxgripRunMenuItem:(NSMenuItem*)item
{
	dispatch_block_t action = item.representedObject;
	if (action != nil) {
		action();
	}
}

@end
