// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamSet.hpp
	@brief The parameters of one native effect instance: values, keyframes, curves, and controls.

	Introduced in OfxGrip 0.5.0. Every read and write goes through this class, so the phase rule and
	the observers apply to all of them. A parameter of a type the host lacks reads as its default,
	and a write to it is `Unsupported`.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/ofx/effect/RenderSnapshot.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>
#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! A normalized default that was converted to pixels of a project (Q-RESOLVE-005). `values` is
    empty when the value came from a project or a user, which the framework leaves alone. */
struct PlacedDefault {
	Point2D size;
	std::vector<double> values;
};
/*! By parameter name. */
using PlacedDefaults = std::map<std::string, PlacedDefault>;

/*! A change of a parameter's control. The members the call changes are set. */
struct ParamControlChange {
	struct Range {
		std::vector<double> low;   /*!< One number per dimension. */
		std::vector<double> high;
		bool display{false};       /*!< The range of the slider. */
	};
	std::optional<std::string> label;
	std::optional<bool> secret;
	std::optional<bool> enabled;
	std::optional<std::vector<ChoiceEntry>> options;
	std::optional<Range> range;
};

/*! Sees the parameter traffic of an instance. A render thread reads parameters, so `afterRead`
    may run on any thread. */
class ParamObserver {
public:
	virtual ~ParamObserver() = default;
	/*! Runs before a write. It may change the value, and an error rejects the write. Setting
	    `answered` ends the write there, and the caller sees success. */
	virtual Error beforeWrite(const ParamDeclaration& param, std::optional<Time> time, Value& value, bool& answered) { (void)param; (void)time; (void)value; (void)answered; return Error::none(); }
	virtual void afterWrite(const ParamDeclaration& param, std::optional<Time> time, const Value& value) { (void)param; (void)time; (void)value; }
	/*! Runs after a read. It may replace the value the caller gets. */
	virtual void afterRead(const ParamDeclaration& param, std::optional<Time> time, Value& value) { (void)param; (void)time; (void)value; }
	/*! `beforeWrite` for a label, a visibility or enabled flag, the entries of a choice, or a
	    range. It may change the members that are set. */
	virtual Error beforeControlChange(const ParamDeclaration& param, ParamControlChange& change, bool& answered) { (void)param; (void)change; (void)answered; return Error::none(); }
	virtual void afterControlChange(const ParamDeclaration& param, const ParamControlChange& change) { (void)param; (void)change; }
	/*! Runs after a label or the flags were read, with those members set. It may replace them. */
	virtual void afterControlRead(const ParamDeclaration& param, ParamControlChange& read) { (void)param; (void)read; }
};

class ParamSet {
public:
	ParamSet(HostInstance& host, const std::deque<ParamDeclaration>& declarations);
	ParamSet(const ParamSet&) = delete;
	ParamSet& operator=(const ParamSet&) = delete;

	const ParamDeclaration* declaration(ParameterId id) const noexcept;
	const ParamDeclaration* declaration(std::string_view name) const noexcept;
	/*! Every parameter, in the order it was declared. */
	std::vector<const ParamDeclaration*> declarations() const;
	/*! Names a parameter the effect did not declare itself, such as a kernel's. The handle is empty when
	    no parameter has the name. */
	ParamHandle handle(std::string_view name) const;
	/*! Whether the host has the parameter. */
	bool exists(const ParamHandle& param) const noexcept;
	/*! The host's handle, or null. */
	OfxParamHandle raw(const ParamHandle& param) const noexcept;
	/*! The parameter's property set, for a property without a call of its own. */
	PropertySet properties(const ParamHandle& param) const;

	/*! The value at a time, or at the host's current time without one. A failed read gives the
	    declared default. */
	template <typename T>
	T get(const ParamOf<T>& param, std::optional<Time> time = std::nullopt) const
	{
		Value value;
		read(param.id, time, value);
		return detail::paramValueAs<T>(value, T{});
	}
	/*! Sets the value, or a keyframe at a time. A host that cannot animate the parameter sets the
	    value. `WrongPhase` during a render or a geometry action. */
	template <typename T>
	Error set(const ParamOf<T>& param, const std::type_identity_t<T>& value, std::optional<Time> time = std::nullopt)
	{
		return write(param.id, time, detail::paramValue(value));
	}
	Error read(ParameterId id, std::optional<Time> time, Value& out) const;
	Error write(ParameterId id, std::optional<Time> time, Value value);

	/*! The rate of change per frame at a time, one number per dimension. */
	Error derivative(const ParamHandle& param, Time time, std::vector<double>& out) const;
	/*! The sum over time, one number per dimension. */
	Error integral(const ParamHandle& param, Time from, Time to, std::vector<double>& out) const;

	Error keyCount(const ParamHandle& param, unsigned& out) const;
	Error keyTimes(const ParamHandle& param, std::vector<Time>& out) const;
	Error deleteKey(const ParamHandle& param, Time time);
	Error deleteAllKeys(const ParamHandle& param);
	/*! Replaces the keyframes of a parameter, as one undo step. Without any, the parameter has none
	    afterwards, and the host decides which value stays.
	    @discussion The keyframes stay as they are, and the answer is an error, for a parameter that does
	    not animate and where a write is not allowed. The host chooses how the value moves between two of
	    them. Introduced in OfxGrip 0.5.0. */
	template <typename T>
	Error setKeys(const ParamOf<T>& param, const std::vector<std::pair<Time, std::type_identity_t<T>>>& keys)
	{
		std::vector<std::pair<Time, Value>> values;
		for (const auto& [time, value] : keys) {
			values.emplace_back(time, detail::paramValue(value));
		}
		return writeKeys(param, values);
	}
	Error writeKeys(const ParamHandle& param, const std::vector<std::pair<Time, Value>>& keys);
	/*! Copies the value and every keyframe between two parameters of one type, key by key
	    (Q-RESOLVE-006). */
	Error copy(const ParamHandle& to, const ParamHandle& from, Time offset = 0);

	/*! A curve at a time and a position. Where the host lacks the parameter the curve is the
	    declared one, read as straight lines. */
	Error curveValue(const ParametricParam& param, int curve, Time time, double position, double& out) const;
	Error curvePoints(const ParametricParam& param, int curve, Time time, std::vector<Point2D>& out) const;
	Error addCurvePoint(const ParametricParam& param, int curve, Time time, Point2D point, bool addKey = false);
	Error setCurvePoint(const ParametricParam& param, int curve, Time time, int index, Point2D point, bool addKey = false);
	Error deleteCurvePoint(const ParametricParam& param, int curve, int index);
	Error deleteCurvePoints(const ParametricParam& param, int curve);

	Error setLabel(const ParamHandle& param, const std::string& label);
	Error setSecret(const ParamHandle& param, bool secret);
	Error setEnabled(const ParamHandle& param, bool enabled);
	/*! Both flags in one change. */
	Error setFlags(const ParamHandle& param, bool secret, bool enabled);
	Error label(const ParamHandle& param, std::string& out) const;
	Error flags(const ParamHandle& param, bool& secret, bool& enabled) const;
	/*! Replaces the entries of a choice. Resolve and other hosts keep the entries of the first
	    description (Q-RESOLVE-021). */
	Error setOptions(const ParamHandle& param, const std::vector<ChoiceEntry>& options);
	template <typename T>
	Error setRange(const ParamOf<T>& param, const std::type_identity_t<T>& low, const std::type_identity_t<T>& high) { return writeRange(param.id, false, detail::valueNumbers(detail::paramValue(low)), detail::valueNumbers(detail::paramValue(high))); }
	template <typename T>
	Error setDisplayRange(const ParamOf<T>& param, const std::type_identity_t<T>& low, const std::type_identity_t<T>& high) { return writeRange(param.id, true, detail::valueNumbers(detail::paramValue(low)), detail::valueNumbers(detail::paramValue(high))); }
	/*! Either range, one number per dimension. A dimension without a number keeps its bound. */
	Error writeRange(ParameterId id, bool display, std::vector<double> low, std::vector<double> high);

	/*! One undo step for the writes in the scope. */
	class Edit {
	public:
		Edit(ParamSet& set, std::string_view name) : host_(set.host_), open_(host_.beginEdit(name).ok()) {}
		~Edit() { if (open_) { host_.endEdit(); } }
		Edit(const Edit&) = delete;
		Edit& operator=(const Edit&) = delete;

	private:
		HostInstance& host_;
		bool open_;
	};

	/*! Adds an observer. It outlives the set. Call it before the instance renders: in `created`,
	    or while the context is described. */
	void addObserver(ParamObserver& observer) { observers_.push_back(&observer); }
	/*! Puts every value at a time, and the samples of every curve, into a snapshot. */
	void readInto(RenderSnapshotBuilder& builder, Time time) const;
	/*! Converts the normalized defaults that `placed` does not hold, and moves the converted ones
	    that nobody changed to a project that has grown (Q-RESOLVE-041). Until a call can write the
	    move, every read gives the moved value. */
	Error placeDefaults(PlacedDefaults& placed, bool& changed);
	/*! Sets the values that were set outside an action again, inside the sync that precedes a save
	    (Q-RESOLVE-047). */
	void repeatOutsideWrites();
	/*! The host changed the parameter since, so its value stands. */
	void forgetOutsideWrites(std::string_view name);

private:
	struct Entry {
		ParamDeclaration declaration;
		ParamType hostType{ParamType::Double};
		OfxParamHandle handle{nullptr};
		PropertySet properties;
	};
	const Entry* find(ParameterId id) const noexcept;
	Error present(ParameterId id, const Entry*& out) const;
	Error writable(ParameterId id, const Entry*& out) const;
	Error fetch(const Entry& entry, std::optional<Time> time, Value& out) const;
	Error store(const Entry& entry, std::optional<Time> time, const Value& value) const;
	Error storeKey(const Entry& entry, Time time, const Value& value);
	void dropAddedKeys(const Entry& entry, const std::vector<Time>& written) const;
	void followProject(const Entry& entry, Value& value) const;
	void noteWrite(ParameterId id, std::optional<Time> time, const Value& value);
	Error changeControl(ParameterId id, ParamControlChange change);
	Error applyControl(const Entry& entry, const ParamControlChange& change) const;
	Error applyOptions(const Entry& entry, const std::vector<ChoiceEntry>& options) const;
	Error applyRange(const Entry& entry, const ParamControlChange::Range& range) const;

	HostInstance& host_;
	std::deque<Entry> entries_;
	std::map<ParameterId, const Entry*> byId_;
	std::map<std::string, const Entry*, std::less<>> byName_;
	std::vector<ParamObserver*> observers_;
	mutable std::mutex placedMutex_;
	PlacedDefaults placed_;
	/*! The keys written to a parameter since its first one, in one edit. */
	struct NewKeys {
		std::uint64_t edit{0};
		std::vector<Time> times;
	};
	std::mutex newKeysMutex_;
	std::map<ParameterId, NewKeys> newKeys_;
	std::mutex outsideMutex_;
	/*! The last value set outside an action for each time, or for no time, in the order of the
	    writes: an untimed write after a keyframe can replace it. */
	std::map<ParameterId, std::vector<std::pair<std::optional<Time>, Value>>> outside_;
};

OFXGRIP_NAMESPACE_END
