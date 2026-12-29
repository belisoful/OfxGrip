// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamEdit.hpp
	@brief Reading, writing, and showing parameters outside a render.

	Introduced in OfxGrip 0.5.0. A host accepts a new value while it reports a user's change or a click, drag,
	or key event. A hook that runs then receives a `ParamWriter`. No other hook does.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/ClipInfo.hpp>
#include <ofxgrip/adapters/aegrip/HostTime.hpp>
#include <ofxgrip/adapters/aegrip/InputFrames.hpp>
#include <ofxgrip/adapters/aegrip/Instance.hpp>
#include <ofxgrip/adapters/aegrip/Parameters.hpp>
#include <ofxgrip/adapters/aegrip/HostProfile.hpp>
#include <ofxgrip/adapters/aegrip/LayerGrid.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN
class ImageEffect;
OFXGRIP_NAMESPACE_END

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! A keyframe of a parameter. */
struct ParamKey {
	HostTime time{};
	ParamValue value{};
};

/*! A change of a parameter's keyframes: first the removals, then the keyframes to write. */
struct ParamKeyEdit {
	bool removesAll{false};
	std::vector<HostTime> removed{};
	/*! A keyframe at a time that has one already takes its place. */
	std::vector<ParamKey> written{};
};

/*! What a parameter edit needs from the host. The adapter implements it. */
class ParamHost {
public:
	virtual ~ParamHost() = default;
	virtual const HostProfile& profile() const noexcept = 0;
	/*! The layer the effect is on, at full resolution. */
	virtual LayerGrid grid() const = 0;
	/*! Reads the value at the host's current time. */
	virtual Error readCurrent(const ParamSpec& spec, ParamValue& out) = 0;
	virtual Error write(const ParamSpec& spec, const ParamValue& value) = 0;
	virtual Error setHidden(const ParamSpec& spec, bool hidden) = 0;
	virtual Error setEnabled(const ParamSpec& spec, bool enabled) = 0;
	virtual Error setName(const ParamSpec& spec, const std::string& name) = 0;
	/*! Shows other labels in a popup, whose number can be smaller than the declared one. */
	virtual Error setEntries(const ParamSpec& spec, const std::vector<PopupEntry>& entries);
	/*! Reads the value at a time. */
	virtual Error readAt(const ParamSpec& spec, HostTime time, ParamValue& out) = 0;
	/*! The times of the parameter's keyframes, in order. Empty for a parameter without any. */
	virtual Result<std::vector<HostTime>> keyTimes(const ParamSpec& spec) = 0;
	virtual Error editKeys(const ParamSpec& spec, const ParamKeyEdit& edit);
	/*! The host's current time. */
	virtual HostTime currentTime() const = 0;
	/*! The frames per second of the project. */
	virtual Rational frameRate() const = 0;
	/*! How long the effect is. */
	virtual HostTime duration() const = 0;
	/*! The width of a layer pixel over its height. */
	virtual double pixelAspect() const { return 1; }
	virtual void showMessage(std::string text) = 0;
	/*! Lends a frame of the effect's input. */
	virtual Error readInput(HostTime time, const InputUse& use);
	/*! Never null. */
	virtual std::unique_ptr<ProgressDialog> startProgress(const std::string& title);
	virtual Error movePlayhead(HostTime time);
	/*! Where the applied effects of this kind start, in order. */
	virtual Result<std::vector<HostTime>> effectStarts();
	/*! Shows a color dialog, and waits for the user. Nothing for a cancel. */
	virtual Result<std::optional<RGB>> pickColor(const std::string& title, const RGB& start);
	/*! OfxGrip's effect, or null in a test without a host. */
	virtual ImageEffect* native() const noexcept { return nullptr; }
};

/*! Reads the parameters' current values. */
class ParamReader {
public:
	ParamReader(const ParamTable& params, ParamHost& host) : params_(params), host_(host) {}

	/*! The current value. A parameter the host does not offer gives its default. A failure of the host
	    throws. */
	template <typename Handle>
	typename Handle::ValueType value(Handle handle) const
	{
		using V = typename Handle::ValueType;
		const ParamValue found = read(handle.id);
		if constexpr (Handle::kType == ParamType::Arbitrary) {
			return *static_cast<const V*>(found.arbitrary.get());
		} else {
			return found.value.template as<V>();
		}
	}
	/*! The key of the chosen popup entry. */
	std::string entry(PopupParam popup) const;
	const HostProfile& profile() const noexcept { return host_.profile(); }

	/*! The value of a parameter by its disk ID, for code that works on any declaration. An undeclared ID
	    throws, here and below. */
	ParamValue read(ParameterId id) const;
	/*! The value at a time. */
	ParamValue readAt(ParameterId id, HostTime time) const;
	/*! The times of a parameter's keyframes. An error where the host does not tell. */
	Result<std::vector<HostTime>> keyTimes(ParameterId id) const;
	/*! The host's current time. */
	HostTime currentTime() const { return host_.currentTime(); }
	/*! The frames per second of the project. */
	Rational frameRate() const { return host_.frameRate(); }
	/*! How long the effect is. */
	HostTime duration() const { return host_.duration(); }
	/*! The size in pixels of the layer the effect is on, at full resolution. */
	Point2D layerSize() const
	{
		const LayerGrid grid = host_.grid();
		return {static_cast<double>(grid.width()), static_cast<double>(grid.height())};
	}
	/*! The width of a layer pixel over its height. */
	double pixelAspect() const { return host_.pixelAspect(); }
	/*! The clip of the sequence the effect is on. OpenFX does not describe it, so this gives nothing. */
	std::optional<ClipInfo> clip() const { return std::nullopt; }
	const ParamTable& table() const noexcept { return params_; }
	/*! OfxGrip's effect, for its services and its components. Null in a test without a host. */
	ImageEffect* native() const noexcept { return host_.native(); }

protected:
	const ParamSpec& spec(ParameterId id) const;
	ParamValue accepted(const ParamSpec& spec, ParamValue value) const;
	const ParamTable& params_;
	ParamHost& host_;
};

/*! Reads and writes the parameters' current values. */
class ParamWriter : public ParamReader {
public:
	using ParamReader::ParamReader;

	/*! Writes a value, brought into the parameter's range. The user can undo it. */
	template <typename Handle>
	Error set(Handle handle, typename Handle::ValueType value)
	{
		if constexpr (Handle::kType == ParamType::Arbitrary) {
			return write(handle.id, {{}, std::make_shared<const typename Handle::ValueType>(std::move(value))});
		} else {
			return write(handle.id, {Value(std::move(value)), nullptr});
		}
	}
	/*! Chooses a popup entry by its key. */
	Error setEntry(PopupParam popup, std::string_view key);
	/*! Writes the value of a parameter by its disk ID. */
	Error write(ParameterId id, ParamValue value);
	/*! Replaces the keyframes of a parameter. Without any keys the parameter has no keyframes afterwards, and
	    the host decides which value remains. The host chooses how the value moves between two of them. The
	    user can undo it as one step.

		@return An error for a layer, a path, or an arbitrary value, for a parameter that does not animate,
		and in a host that cannot animate it. The keyframes then stay. */
	template <typename Handle>
	Error setKeys(Handle handle, const std::vector<std::pair<HostTime, typename Handle::ValueType>>& keys)
	{
		ParamKeyEdit edit{true, {}, {}};
		for (const auto& [time, value] : keys) {
			edit.written.push_back({time, {Value(value), nullptr}});
		}
		return editKeys(handle.id, std::move(edit));
	}
	/*! Changes the keyframes of a parameter by its disk ID. The errors are those of `setKeys`. */
	Error editKeys(ParameterId id, ParamKeyEdit edit);
	/*! Shows a text to the user. */
	void showMessage(std::string text) { host_.showMessage(std::move(text)); }
	/*! Lets the user pick a color in the system's dialog, because OpenFX has none (`core/ColorPicker.hpp`).
	    The call returns after the user closed it. The host can call the effect meanwhile, so hold no lock.

		@return Nothing for a cancel, and an error on Linux. */
	Result<std::optional<RGB>> pickColor(const std::string& title, const RGB& start) { return host_.pickColor(title, start); }
};

/*! A user's change of a parameter, or a click on a button. */
class ParamChange : public ParamWriter {
public:
	ParamChange(ParameterId changed, Instance& instance, const ParamTable& params, ParamHost& host)
	: ParamWriter(params, host), changed_(changed), instance_(instance)
	{
	}
	/*! The parameter that changed. */
	ParameterId changed() const noexcept { return changed_; }
	/*! Whether a parameter is the one that changed. */
	template <typename Handle>
	bool is(Handle handle) const noexcept
	{
		return handle.id == changed_;
	}
	Instance& instance() noexcept { return instance_; }

	/*! Lends a frame of the effect's input: the clip `Source` with the effects before this one. It takes as
	    long as a render, so read frames only for a click that asks for them.

		@return The error of `use`, or an error where the host gives no image outside a render. */
	Error readInput(HostTime time, const InputUse& use) { return host_.readInput(time, use); }
	/*! The host's progress window for a long analysis. Where the host has none, the object shows nothing and
	    never cancels. */
	std::unique_ptr<ProgressDialog> startProgress(const std::string& title) { return host_.startProgress(title); }
	/*! Moves the host's time marker. An error in a host that does not let an effect do so. */
	Error movePlayhead(HostTime time) { return host_.movePlayhead(time); }
	/*! The start of each applied effect of this kind, this one among them, from the earliest. OpenFX tells
	    each effect only its own range, so the answer comes from the effects that live in this process. An
	    effect on another timeline of the project is among them. */
	Result<std::vector<HostTime>> effectStarts() { return host_.effectStarts(); }

private:
	ParameterId changed_;
	Instance& instance_;
};

/*! Changes how parameters look. A layer parameter is an input clip, whose look an effect cannot change. */
class ParamAppearance : public ParamReader {
public:
	using ParamReader::ParamReader;

	template <typename Handle>
	Error setHidden(Handle handle, bool hidden)
	{
		return hide(handle.id, hidden);
	}
	template <typename Handle>
	Error setEnabled(Handle handle, bool enabled)
	{
		return enable(handle.id, enabled);
	}
	/*! @return An error for a name above 31 bytes. */
	template <typename Handle>
	Error setName(Handle handle, const std::string& name)
	{
		return rename(handle.id, name);
	}

	/*! Shows other entries in a popup, such as the ones that fit the choice in another popup. The project
	    keeps the row of the user's choice, so the declaration states as many entries as the longest list has,
	    and its keys name the rows.

		@return An error for more entries than the declaration has, for an empty list, for fewer than the row
		that is chosen, and in a host that keeps a menu's first entries (Q-RESOLVE-021). An OpenFX menu shows
		no separators, so a separator that is not where the declaration has one is an error too. */
	Error setEntries(PopupParam popup, const std::vector<PopupEntry>& entries);

	/*! The same by a disk ID. */
	Error hide(ParameterId id, bool hidden);
	Error enable(ParameterId id, bool enabled);
	Error rename(ParameterId id, const std::string& name);
};

OFXGRIP_AEGRIP_NAMESPACE_END
