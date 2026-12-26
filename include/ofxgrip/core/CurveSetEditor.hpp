// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CurveSetEditor.hpp
	@brief An editor for a curves parameter: one labeled strip per channel, stacked from the top.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripCurveSetEditorView` as a `ViewContent`. The
	strips are `CurveEditor`s and share the view's height. A channel edited back to its neutral
	curve leaves the set.

	The editor keeps its own undo history, because a host can leave an edit made in a window out of
	its history (Q-RESOLVE-047). The keys are Command-Z and Shift-Command-Z on macOS, and Control-Z,
	Control-Y, and Shift-Control-Z elsewhere. The contextual menu has both as well.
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
	/*! Shows a set without reporting an edit. A set that differs from the one shown empties the undo
	    history, because the change came from elsewhere. */
	void setCurves(const CurveSet& set);

	/*! The most edits the history holds. */
	static constexpr std::size_t kUndoDepth = 100;
	bool canUndo() const noexcept { return !pressed_ && !undo_.empty(); }
	bool canRedo() const noexcept { return !pressed_ && !redo_.empty(); }
	/*! Takes back the last edit and commits the result. Returns false without an edit to take back,
	    and during a drag. */
	bool undo();
	/*! Applies the last edit `undo` took back and commits the result. */
	bool redo();
	/*! The modifier convention the undo keys read. */
	bool macConvention{kOverlayMacConvention};

	std::size_t count() const noexcept { return strips_.size(); }
	CurveEditor& editor(std::size_t index) { return *strips_.at(index).editor; }
	/*! The part of the view a strip covers, without its label. */
	RectD stripBounds(std::size_t index) const noexcept;
	/*! The size at which each strip has FxGrip's height of 72 points. */
	WindowSize preferredSize(double width = 320) const noexcept;

	/*! Runs on every step of a drag, for live feedback. */
	std::function<void(const CurveSet&)> onEdit;
	/*! Runs when an edit ends, and after an undo or a redo: one undo step. */
	std::function<void(const CurveSet&)> onCommit;

	void draw(DrawKit& kit) override;
	void mouseDown(const ViewMouse& mouse) override;
	void mouseDragged(const ViewMouse& mouse) override;
	void mouseUp(const ViewMouse& mouse) override;
	void mouseMoved(const ViewMouse& mouse) override;
	void mouseExited() override;
	/*! Undo and redo, or else the key of the strip last clicked. An undo key is taken even with
	    nothing to undo. The host would otherwise undo an edit of its own. */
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
	void show(const CurveSet& set);
	void store(const CurveChannel& channel, const CurveData& curve, bool commit);
	void report(bool commit) const;
	/*! Moves one step from one history to the other. */
	bool step(std::vector<CurveSet>& from, std::vector<CurveSet>& to);
	/*! Gives every strip its share of the view. */
	void layOut();

	std::vector<Strip> strips_;
	CurveSet set_;
	/*! The set before the drag under way, or else the set shown. */
	CurveSet committed_;
	std::vector<CurveSet> undo_;
	std::vector<CurveSet> redo_;
	const Strip* active_{nullptr};
	const Strip* hovered_{nullptr};
	bool pressed_{false};
};

OFXGRIP_NAMESPACE_END
