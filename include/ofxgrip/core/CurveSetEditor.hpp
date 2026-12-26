// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CurveSetEditor.hpp
	@brief An editor for a curves parameter: one labeled strip per channel, stacked from the top.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripCurveSetEditorView` as a `ViewContent`. The
	strips are `CurveEditor`s and share the view's height. A channel edited back to its neutral
	curve leaves the set.
*/
#pragma once

#include <ofxgrip/core/CurveEditor.hpp>

#include <functional>
#include <memory>
#include <span>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The stacked editor. Introduced in OfxGrip 0.5.0. */
class CurveSetEditor final : public ViewContent {
public:
	/*! Every strip starts with `style`. `editor(index).setStyle` changes one. */
	explicit CurveSetEditor(std::span<const CurveChannel> channels, const CurveEditorStyle& style = {});

	const CurveSet& curves() const noexcept { return set_; }
	/*! Shows a set without reporting an edit. */
	void setCurves(const CurveSet& set);

	std::size_t count() const noexcept { return strips_.size(); }
	CurveEditor& editor(std::size_t index) { return *strips_.at(index).editor; }
	/*! The part of the view a strip covers, without its label. */
	RectD stripBounds(std::size_t index) const noexcept;
	/*! The size at which each strip has FxGrip's height of 72 points. */
	WindowSize preferredSize(double width = 320) const noexcept;

	/*! Runs on every step of a drag, for live feedback. */
	std::function<void(const CurveSet&)> onEdit;
	/*! Runs when an edit ends: one undo step. */
	std::function<void(const CurveSet&)> onCommit;

	void draw(DrawKit& kit) override;
	void mouseDown(const ViewMouse& mouse) override;
	void mouseDragged(const ViewMouse& mouse) override;
	void mouseUp(const ViewMouse& mouse) override;
	void mouseMoved(const ViewMouse& mouse) override;
	void mouseExited() override;
	/*! Goes to the strip last clicked. */
	bool keyDown(int keySymbol, OverlayModifiers modifiers) override;
	std::vector<ViewMenuItem> menu(const Point2D& position) override;
	/*! The text of the strip under the mouse, or else of the strip last clicked. */
	std::string toolTip() const override;

private:
	struct Strip {
		CurveChannel channel;
		std::unique_ptr<CurveEditor> editor;
	};

	/*! The strip under a position, or null. */
	const Strip* stripAt(const Point2D& position) const noexcept;
	ViewMouse inside(const Strip& strip, const ViewMouse& mouse) const noexcept;
	void store(const CurveChannel& channel, const CurveData& curve, bool commit);
	/*! Gives every strip its share of the view. */
	void layOut();

	std::vector<Strip> strips_;
	CurveSet set_;
	const Strip* active_{nullptr};
	const Strip* hovered_{nullptr};
	bool pressed_{false};
};

OFXGRIP_NAMESPACE_END
