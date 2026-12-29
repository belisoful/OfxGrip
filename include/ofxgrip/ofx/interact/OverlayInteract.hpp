// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  OverlayInteract.hpp
	@brief The overlay interact: the OpenFX interact actions, their arguments, the draw kits, and the
	       live overlay of one effect instance.

	The overlay was introduced in OfxGrip 0.4.0. The header and `OverlayOwner` were introduced in
	0.5.0. The interact decodes pen and key actions into the control's calls, tracks the modifier
	keys from key events (Q-OFX-ANY-005), and brackets a drag in one parameter edit so it undoes as
	one step.
*/
#pragma once

#include <ofxgrip/core/Overlay.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/Suites.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <memory>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

struct GlFunctions;

/*! The Natron extension that carries the device pixel ratio (Q-NATRON-003). */
inline constexpr const char* kInteractPropScreenPixelRatio = "OfxInteractPropScreenPixelRatio";

/*! The interact actions' arguments. */
struct InteractArgs {
	Time time{0};
	Point2D renderScale{1, 1};
	Point2D pixelScale{1, 1};          /*!< Canonical units per screen pixel; (1, 1) when missing. */
	Point2D penPosition;               /*!< Canonical coordinates. */
	Point2D penViewportPosition;
	double penPressure{1};
	OverlayColor background{0, 0, 0, 1};
	double screenPixelRatio{1};        /*!< Clamped to at least 1. */
	int keySymbol{0};
	std::string keyString;
	void* drawContext{nullptr};        /*!< The `OfxDrawContextHandle` of a draw action on a V2 interact. */
};

InteractArgs readInteractArgs(const PropertySet& in);

/*! The kit over the OpenFX 1.5 draw suite. */
class DrawSuiteKit final : public DrawKit {
public:
	DrawSuiteKit(const OfxDrawSuiteV1* suite, void* context) : suite_(suite), context_(context) {}
	/*! Fills rectangles and polygons with horizontal lines, for a host that draws their outlines alone
	    (Q-RESOLVE-060). `lineStep` is the height of a screen pixel in the host's units; 0 leaves the
	    filling to the host, as a new kit does. Introduced in OfxGrip 0.5.0. */
	void fillWithLines(double lineStep) noexcept { lineStep_ = lineStep; }
	OverlayColor standardColor(OverlayColorRole role) override;
	void setColor(const OverlayColor& color) override;
	void setLineWidth(float width) override;
	void setStipple(OverlayStipple pattern) override;
	void lines(const std::vector<Point2D>& points) override;
	void lineStrip(const std::vector<Point2D>& points) override;
	void lineLoop(const std::vector<Point2D>& points) override;
	void rectangle(const Point2D& a, const Point2D& b) override;
	void polygon(const std::vector<Point2D>& points) override;
	void ellipse(const Point2D& a, const Point2D& b) override;
	void text(const std::string& utf8, const Point2D& position, OverlayTextAlign align) override;

private:
	void draw(int primitive, const std::vector<Point2D>& points);
	void fillLines(const std::vector<Point2D>& outline);
	const OfxDrawSuiteV1* suite_;
	void* context_;
	double lineStep_{0};
	float lineWidth_{0};
	OverlayStipple stipple_{OverlayStipple::Solid};
};

/*! The kit over OpenGL 2.1 immediate mode, for hosts without the draw suite. It draws through
    a `GlFunctions` table, reads the current matrices, and leaves the modelview matrix current
    (Q-NUKE-011). */
class GlDrawKit final : public DrawKit {
public:
	/*! Binds to the platform's OpenGL and the current context. Without either (a machine with
	    no OpenGL, a headless host, a test) every call is a no-op, so a draw action still
	    succeeds. */
	GlDrawKit();
	/*! Binds to a given table. A null or incomplete table, or one that reports no current
	    context, makes every call a no-op. The table outlives the kit. Introduced in OfxGrip
	    0.5.0. */
	explicit GlDrawKit(const GlFunctions* functions);
	/*! Whether the process can reach the platform's OpenGL. */
	static bool available() noexcept;
	/*! Whether a context was current when the kit was made. */
	bool active() const noexcept { return active_; }
	OverlayColor standardColor(OverlayColorRole role) override;
	void setColor(const OverlayColor& color) override;
	void setLineWidth(float width) override;
	void setStipple(OverlayStipple pattern) override;
	void lines(const std::vector<Point2D>& points) override;
	void lineStrip(const std::vector<Point2D>& points) override;
	void lineLoop(const std::vector<Point2D>& points) override;
	void rectangle(const Point2D& a, const Point2D& b) override;
	void polygon(const std::vector<Point2D>& points) override;
	void ellipse(const Point2D& a, const Point2D& b) override;
	void text(const std::string& utf8, const Point2D& position, OverlayTextAlign align) override;
	/*! Restores the modelview matrix mode. Called when a draw action ends. */
	void finish();

private:
	void emit(unsigned mode, const std::vector<Point2D>& points);
	const GlFunctions* gl_{nullptr};
	bool active_{false};
};

/*! The effect behind an overlay. */
class OverlayOwner {
public:
	virtual ~OverlayOwner() = default;
	virtual HostInstance& host() = 0;
	/*! The control over the owner's parameters, or null for no overlay. */
	virtual std::unique_ptr<OverlayControl> createOverlay() = 0;
	/*! Runs when an edit through the overlay changed a parameter. */
	virtual void flush() = 0;
};

/*! One live overlay: the control, the effect it edits, and the drag in progress. */
class OverlayInteract {
public:
	/*! Creates the owner's control. `hasControl()` is false when the owner returned none. */
	OverlayInteract(std::unique_ptr<OverlayOwner> owner, void* handle);
	~OverlayInteract();
	bool hasControl() const noexcept { return control_ != nullptr; }
	OverlayInteract(const OverlayInteract&) = delete;
	OverlayInteract& operator=(const OverlayInteract&) = delete;

	/*! Runs one interact action. Pen and key actions answer `kOfxStatOK` when the control used
	    them and `kOfxStatReplyDefault` otherwise. Every action answers `kOfxStatReplyDefault` once
	    the effect is destroyed. */
	OfxStatus dispatch(Action action, const PropertySet& in, const PropertySet& out);

	OverlayControl& control() noexcept { return *control_; }
	OverlayModifiers modifiers() const noexcept { return modifiers_; }
	/*! The geometry of the last action, for tests and probes. */
	const OverlayGeometry& lastGeometry() const noexcept { return geometry_; }
	/*! The number of draws so far. */
	unsigned drawCount() const noexcept { return draws_; }
	/*! The `OfxInteractHandle`. */
	void* handle() const noexcept { return handle_; }

private:
	OverlayGeometry geometryFor(const InteractArgs& args);
	void applyModifier(int keySymbol, bool down);
	OfxStatus draw(const InteractArgs& args);
	OfxStatus pen(Action action, const InteractArgs& args);
	OfxStatus key(Action action, const InteractArgs& args);
	void beginEdit();
	/*! Closes the undo step without a flush. */
	void closeEdit();
	/*! Closes the drag's edit, flushing when the drag changed anything. */
	void endEdit();

	std::unique_ptr<OverlayOwner> owner_;
	HostInstance& host_;
	std::weak_ptr<const void> effectLife_;
	std::unique_ptr<OverlayControl> control_;
	void* handle_;
	OverlayModifiers modifiers_;
	OverlayGeometry geometry_;
	Point2D lastPen_;
	double canonicalScale_{1.0};  /*!< Q-RESOLVE-041: the effect's canonical units per host unit. */
	bool editing_{false};   /*!< A press opened an edit. */
	bool editOpen_{false};  /*!< The host accepted it. */
	bool changedInDrag_{false};
	unsigned draws_{0};
};

/*! Maps an OpenFX key symbol to the modifier it carries, honoring the platform's mapping
    (Q-OFX-ANY-005). Returns false for a key that is no modifier. */
bool interactModifierForKey(int keySymbol, bool macMapping, OverlayModifier& out) noexcept;

OFXGRIP_NAMESPACE_END
