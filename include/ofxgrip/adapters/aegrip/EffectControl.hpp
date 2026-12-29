// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectControl.hpp
	@brief The controls an effect draws itself: an overlay on its layer, and a parameter's control.

	Introduced in OfxGrip 0.5.0. A control composes the parts of `core/Overlay.hpp` on a canvas that counts
	up from the bottom. An overlay's canvas is OpenFX's: square pixels of the project at full resolution.
	`OverlayGeometry::imageBounds` is the layer. A parameter's control has a canvas of its own, in screen
	pixels, and `imageBounds` is the size the parameter declared.

	OpenFX hosts seldom let an effect draw in their parameter panel (Q-RESOLVE-019). The adapter shows a
	parameter's control over the image, in a panel that a checkbox after the parameter opens.

	The adapter makes one control for each viewer of the host. All calls come on the main thread. OpenFX lets
	a plug-in choose no cursor, so nothing calls `EffectControl::cursor`.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Instance.hpp>
#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/adapters/aegrip/ParamEdit.hpp>
#include <ofxgrip/adapters/aegrip/Parameters.hpp>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! Where a control lies. */
enum class ControlPanel : std::uint8_t {
	Composition = 0,  /*!< Over the layer. */
	Layer,            /*!< After Effects' panel of one layer. No control lies there in an OpenFX host. */
	EffectControls,   /*!< The panel of a parameter. */
};

/*! The cursors a control can ask for. No OpenFX host shows one. */
enum class Cursor : std::uint8_t {
	Host = 0,  /*!< The host chooses. */
	Arrow,
	Crosshairs,
	Finger,
	Hand,
	Eyedropper,
	Pen,
	PenAdd,
	PenDelete,
	ResizeHorizontal,
	ResizeVertical,
	Rotate,
	Count,
};

/*! What a control reaches of the applied effect. The adapter implements it. */
class ControlHost {
public:
	virtual ~ControlHost() = default;
	virtual ParamHost& params() = 0;
	virtual const Instance& instance() = 0;
	/*! The instance for a change by the user, which the adapter then saves. */
	virtual Instance& editInstance() = 0;
	/*! A control is about to write a parameter for the first time in an event. An error refuses the
	    write. */
	virtual Error controlWrites(ParameterId id)
	{
		(void)id;
		return Error::none();
	}
	/*! The user moved a point by the handle the adapter draws, or edited a path. The effect's `paramChanged`
	    hears of it when the parameter notifies, as it does of the same drag in After Effects. */
	virtual void pointMoved(ParameterId id) { (void)id; }
};

/*! The parameters as a control reaches them.

	@discussion The parts use the functions of `OverlayParameters`, which speak the canvas's language. A
	point is a place on the overlay's canvas. An angle is in radians and turns counterclockwise. `value`
	and `set` speak the effect's language: layer pixels that count down, and degrees that turn clockwise.
	Every read gives the value at the current time. The host accepts a write in a click, a drag, or a key
	event. */
class UiParameters final : public OverlayParameters {
public:
	UiParameters(const ParamTable& params, ControlHost& host, ControlPanel panel) : params_(params), host_(host), panel_(panel) {}
	~UiParameters() override;

	bool getPoint(ParameterId id, Time time, Point2D& out) override;
	bool setPoint(ParameterId id, Time time, const Point2D& value) override;
	bool getNumber(ParameterId id, Time time, double& out) override;
	bool setNumber(ParameterId id, Time time, double value) override;
	/*! True for every point parameter over the layer, as in After Effects. The host or the adapter draws the
	    handle. */
	bool hostDrawsHandle(ParameterId id) override;

	/*! The current value, as a render reads it. */
	template <typename Handle>
	typename Handle::ValueType value(Handle handle) const
	{
		return ParamReader(params_, host_.params()).value(handle);
	}
	/*! Writes a value in a click, a drag, or a key event. The user can undo it. */
	template <typename Handle>
	Error set(Handle handle, typename Handle::ValueType value)
	{
		if (Error error = refusal()) {
			return error;
		}
		return ParamWriter(params_, *event_).set(handle, std::move(value));
	}

	/*! Opens the system's color dialog in a click, a drag, or a key event, as `ParamWriter::pickColor` does.
	    It answers without a color when the user cancels. */
	Result<std::optional<RGB>> pickColor(const std::string& title, const RGB& start);

	/*! The applied effect's data. */
	const Instance& instance() const { return host_.instance(); }
	/*! The applied effect's data for writing, in a click, a drag, or a key event only. It throws in
	    any other. No host undoes a change of it. */
	Instance& editInstance();

	/*! The parameters by their disk IDs, for code that works on any declaration. */
	ParamReader reader() const { return {params_, host_.params()}; }
	/*! The same for writing. It throws outside a click, a drag, or a key event, and it lives as long as the
	    event. */
	ParamWriter writer() const;
	/*! Whether the event is a click, a drag, or a key. */
	bool isWritable() const noexcept { return event_ != nullptr; }

	/*! States that a click, a drag, or a key event runs while the object lives. The adapter makes it. */
	class UserEvent {
	public:
		explicit UserEvent(UiParameters& params);
		~UserEvent();
		UserEvent(const UserEvent&) = delete;
		UserEvent& operator=(const UserEvent&) = delete;

	private:
		UiParameters& params_;
		bool outermost_;
	};

	ControlPanel panel() const noexcept { return panel_; }
	const HostProfile& profile() const { return host_.params().profile(); }

private:
	/*! A declared parameter of one of the types, or null. */
	const ParamSpec* find(ParameterId id, std::initializer_list<ParamType> types) const noexcept;
	/*! The error of a write outside an event that takes one. */
	Error refusal() const;

	const ParamTable& params_;
	ControlHost& host_;
	ControlPanel panel_;
	std::unique_ptr<ParamHost> event_;  /*!< The host in a click, a drag, or a key event, and null outside one. */
};

/*! A control the effect draws. Its parts read and write the parameters. A control without parts overrides
    the events, `hoveredPart`, and `dragging`. */
class EffectControl : public OverlayControl {
public:
	explicit EffectControl(UiParameters& params) : OverlayControl(params), params_(params) {}

	UiParameters& params() noexcept { return params_; }
	/*! The cursor over a place of the canvas. OpenFX has no cursor for a plug-in, so the adapter never asks. */
	virtual Cursor cursor(const Point2D& canvasPoint, OverlayModifiers modifiers, const OverlayGeometry& geometry);

private:
	UiParameters& params_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
