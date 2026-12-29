// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/ParamSet.hpp>

#include <ofxgrip/ofx/api/Properties.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>
#include <ofxgrip/ofx/effect/Lowering.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cmath>
#include <thread>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! Two keyframes closer than this are one. */
constexpr Time kSameKey = 1e-6;

/*! Calls a suite function with one argument per dimension: `call(a)` to `call(a, b, c, d)`. */
template <typename T, typename Call>
Error perDimension(std::array<T, 4>& v, int dimensions, const Call& call)
{
	switch (dimensions) {
	case 1: return call(v[0]);
	case 2: return call(v[0], v[1]);
	case 3: return call(v[0], v[1], v[2]);
	default: return call(v[0], v[1], v[2], v[3]);
	}
}

int whole(double value) noexcept
{
	return static_cast<int>(std::lround(std::clamp(value, static_cast<double>(INT_MIN), static_cast<double>(INT_MAX))));
}

/*! The value of a declared type from its numbers. */
Value valueOf(ParamType type, const std::array<double, 4>& v)
{
	switch (type) {
	case ParamType::Double: return Value(v[0]);
	case ParamType::Integer:
	case ParamType::Choice: return Value(whole(v[0]));
	case ParamType::Boolean: return Value(v[0] != 0.0);
	case ParamType::Double2D: return Value(Point2D{v[0], v[1]});
	case ParamType::Integer2D: return Value(Point2D{std::round(v[0]), std::round(v[1])});
	case ParamType::Double3D: return Value(Point3D{v[0], v[1], v[2]});
	case ParamType::Integer3D: return Value(Point3D{std::round(v[0]), std::round(v[1]), std::round(v[2])});
	case ParamType::RGB: return Value(RGB{v[0], v[1], v[2]});
	case ParamType::RGBA: return Value(RGBA{v[0], v[1], v[2], v[3]});
	default: return Value();
	}
}

/*! The declared default as the value a read gives. */
Value declaredDefault(const ParamDeclaration& d)
{
	if (paramDimensions(d.type) > 0) {
		std::array<double, 4> numbers{0, 0, 0, d.defaultValue.empty() ? 1.0 : 0.0};
		const std::vector<double> given = detail::valueNumbers(d.defaultValue);
		std::copy_n(given.begin(), std::min<std::size_t>(given.size(), 4), numbers.begin());
		return valueOf(d.type, numbers);
	}
	if (!d.defaultValue.empty()) {
		return d.defaultValue;
	}
	if (d.type == ParamType::Blob) {
		return Value(Bytes{});
	}
	return Value(d.type == ParamType::StrChoice && !d.options.empty() ? d.options.front().value : std::string());
}

double declaredCurve(const ParamDeclaration& d, int curve, double position)
{
	const auto index = static_cast<std::size_t>(curve);
	if (index >= d.curvePoints.size() || d.curvePoints[index].empty()) {
		return position;
	}
	std::vector<Point2D> points = d.curvePoints[index];
	std::sort(points.begin(), points.end(), [](const Point2D& a, const Point2D& b) { return a.x < b.x; });
	if (position <= points.front().x) {
		return points.front().y;
	}
	for (std::size_t i = 1; i < points.size(); ++i) {
		if (position <= points[i].x) {
			const double span = points[i].x - points[i - 1].x;
			const double t = span > 0.0 ? (position - points[i - 1].x) / span : 1.0;
			return points[i - 1].y * (1.0 - t) + points[i].y * t;
		}
	}
	return points.back().y;
}

/*! Equal within what a host's text or single-precision store changes. */
bool sameNumbers(const std::vector<double>& a, const std::vector<double>& b)
{
	return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](double x, double y) { return std::abs(x - y) <= 1e-6 * std::max({1.0, std::abs(x), std::abs(y)}); });
}

/*! A normalized default in pixels of the project. */
std::vector<double> placedValues(const ParamDeclaration& d, std::vector<double> v, Point2D size, Point2D offset)
{
	const bool absolute = d.doubleType == DoubleType::XAbsolute || d.doubleType == DoubleType::YAbsolute || d.doubleType == DoubleType::XYAbsolute;
	const bool vertical = d.doubleType == DoubleType::Y || d.doubleType == DoubleType::YAbsolute;
	const Point2D origin = absolute ? offset : Point2D{};
	if (d.type == ParamType::Double) {
		v[0] = vertical ? v[0] * size.y + origin.y : v[0] * size.x + origin.x;
	} else {
		v[0] = v[0] * size.x + origin.x;
		v[1] = v[1] * size.y + origin.y;
	}
	return v;
}

bool outgrew(Point2D size, Point2D from)
{
	return size.x > from.x && size.y > from.y;
}

std::vector<double> defaultFractions(const ParamDeclaration& d)
{
	std::vector<double> fractions = detail::valueNumbers(d.defaultValue);
	fractions.resize(static_cast<std::size_t>(paramDimensions(d.type)), 0.0);
	return fractions;
}

Value valueOfNumbers(const std::vector<double>& v)
{
	return v.size() == 1 ? Value(v[0]) : v.size() == 2 ? Value(Point2D{v[0], v[1]}) : Value(Point3D{v[0], v[1], v[2]});
}

}  // namespace

ParamSet::ParamSet(HostInstance& host, const std::deque<ParamDeclaration>& declarations) : host_(host)
{
	for (const ParamDeclaration& declaration : declarations) {
		Entry& entry = entries_.emplace_back();
		entry.declaration = declaration;
		if (const std::optional<ParamType> type = hostParamType(declaration.type, host.profile())) {
			entry.hostType = *type;
			entry.handle = host.findParameter(declaration.name, &entry.properties);
		}
		byId_[declaration.id] = &entry;
		byName_[declaration.name] = &entry;
	}
}

const ParamSet::Entry* ParamSet::find(ParameterId id) const noexcept
{
	const auto it = byId_.find(id);
	return it == byId_.end() ? nullptr : it->second;
}

const ParamDeclaration* ParamSet::declaration(ParameterId id) const noexcept
{
	const Entry* entry = find(id);
	return entry == nullptr ? nullptr : &entry->declaration;
}

ParamHandle ParamSet::handle(std::string_view name) const
{
	const ParamDeclaration* found = declaration(name);
	return found != nullptr ? ParamHandle{found->name, found->id} : ParamHandle{};
}

const ParamDeclaration* ParamSet::declaration(std::string_view name) const noexcept
{
	const auto it = byName_.find(name);
	return it == byName_.end() ? nullptr : &it->second->declaration;
}

std::vector<const ParamDeclaration*> ParamSet::declarations() const
{
	std::vector<const ParamDeclaration*> out;
	for (const Entry& entry : entries_) {
		out.push_back(&entry.declaration);
	}
	return out;
}

bool ParamSet::exists(const ParamHandle& param) const noexcept
{
	return raw(param) != nullptr;
}

OfxParamHandle ParamSet::raw(const ParamHandle& param) const noexcept
{
	const Entry* entry = find(param.id);
	return entry == nullptr ? nullptr : entry->handle;
}

PropertySet ParamSet::properties(const ParamHandle& param) const
{
	const Entry* entry = find(param.id);
	return entry == nullptr ? PropertySet() : entry->properties;
}

Error ParamSet::present(ParameterId id, const Entry*& out) const
{
	out = find(id);
	if (out == nullptr) {
		return Error::make(ErrorCode::NotFound, "The effect declares no such parameter").with("parameter", std::to_string(id));
	}
	if (out->handle == nullptr) {
		return Error::make(ErrorCode::Unsupported, "The host does not have this parameter").with("parameter", out->declaration.name);
	}
	return Error::none();
}

Error ParamSet::writable(ParameterId id, const Entry*& out) const
{
	if (Error e = present(id, out)) {
		return e;
	}
	if (!host_.canWrite()) {
		if (HostInstance::threadPhase() == Phase::None) {
			host_.logOnce("A write of \"" + out->declaration.name + "\" outside an action was refused, because no edit is open. Hold a ParamSet::Edit, or an EditScope in the adapter, around it.");
		}
		return Error::make(ErrorCode::WrongPhase, "Parameter writes are not allowed in this phase").with("phase", std::string(toString(HostInstance::threadPhase()))).with("parameter", out->declaration.name);
	}
	if (out->declaration.hostControlled) {
		return Error::make(ErrorCode::Unsupported, "The host controls this parameter; an effect only reads it").with("parameter", out->declaration.name);
	}
	return Error::none();
}

Error ParamSet::fetch(const Entry& entry, std::optional<Time> time, Value& out) const
{
	const ParameterApiV1 api(host_.suites());
	const auto get = [&](auto*... values) { return time ? api.getAt(entry.handle, *time, values...) : api.get(entry.handle, values...); };
	if (const int dimensions = paramDimensions(entry.hostType); dimensions > 0) {
		std::array<double, 4> numbers{};
		if (paramIsInteger(entry.hostType)) {
			std::array<int, 4> integers{};
			if (Error e = perDimension(integers, dimensions, [&](auto&... v) { return get(&v...); })) {
				return e;
			}
			std::copy(integers.begin(), integers.end(), numbers.begin());
		} else if (Error e = perDimension(numbers, dimensions, [&](auto&... v) { return get(&v...); })) {
			return e;
		}
		out = valueOf(entry.declaration.type, numbers);
		return Error::none();
	}
	switch (entry.hostType) {
	case ParamType::String:
	case ParamType::StrChoice:
	case ParamType::Custom: {
		char* text = nullptr;
		if (Error e = get(&text)) {
			return e;
		}
		out = Value(std::string(text != nullptr ? text : ""));
		return Error::none();
	}
	case ParamType::Blob: {
		OfxBytes bytes{nullptr, 0};
		if (Error e = get(&bytes)) {
			return e;
		}
		out = Value(bytes.data != nullptr ? Bytes(bytes.data, bytes.data + bytes.length) : Bytes{});
		return Error::none();
	}
	default:
		return Error::make(ErrorCode::Unsupported, "The parameter has no value of its own");
	}
}

Error ParamSet::store(const Entry& entry, std::optional<Time> time, const Value& value) const
{
	const ParameterApiV1 api(host_.suites());
	const auto set = [&](auto... values) { return time ? api.setAt(entry.handle, *time, values...) : api.set(entry.handle, values...); };
	const HostInstance::WriteScope writing(host_, entry.declaration.id);
	if (const int dimensions = paramDimensions(entry.hostType); dimensions > 0) {
		const std::vector<double> given = detail::valueNumbers(value);
		if (given.size() != static_cast<std::size_t>(dimensions)) {
			return Error::make(ErrorCode::Value, "The value does not fit the parameter's type").with("value", value.toString());
		}
		std::array<double, 4> numbers{};
		std::copy(given.begin(), given.end(), numbers.begin());
		if (paramIsInteger(entry.hostType)) {
			std::array<int, 4> integers{};
			std::transform(numbers.begin(), numbers.end(), integers.begin(), whole);
			return perDimension(integers, dimensions, [&](auto&... v) { return set(v...); });
		}
		if (paramIsInteger(entry.declaration.type)) {
			std::transform(numbers.begin(), numbers.end(), numbers.begin(), [](double v) { return std::round(v); });
		}
		return perDimension(numbers, dimensions, [&](auto&... v) { return set(v...); });
	}
	switch (entry.hostType) {
	case ParamType::String:
	case ParamType::StrChoice:
	case ParamType::Custom: {
		const std::string* text = value.tryAs<std::string>();
		return text != nullptr ? set(text->c_str()) : Error::make(ErrorCode::Value, "The parameter takes text");
	}
	case ParamType::Blob: {
		const Bytes* bytes = value.tryAs<Bytes>();
		if (bytes == nullptr) {
			return Error::make(ErrorCode::Value, "The parameter takes bytes");
		}
		const OfxBytes data{bytes->data(), bytes->size()};
		return set(&data);
	}
	default:
		return Error::make(ErrorCode::Unsupported, "The parameter has no value of its own");
	}
}

Error ParamSet::storeKey(const Entry& entry, Time time, const Value& value)
{
	// Q-RESOLVE-048: the first key on the Fusion page adds one at the current time with the old
	// value, and the first key can be lost.
	if (!host_.profile().has(Quirk::FirstKeyAddsKeyNow)) {
		return store(entry, time, value);
	}
	unsigned count = 0;
	const bool first = ParameterApiV1(host_.suites()).keyCount(entry.handle, count).ok() && count == 0;
	const std::uint64_t edit = host_.editSerial();
	std::vector<Time> written;
	{
		std::lock_guard<std::mutex> lock(newKeysMutex_);
		NewKeys& keys = newKeys_[entry.declaration.id];
		if (first) {
			keys = NewKeys{edit, {}};
		} else if (edit == 0 || keys.edit != edit) {
			// Keys from before this edit can be the user's.
			keys = NewKeys{};
		}
		if (first || keys.edit != 0) {
			std::erase_if(keys.times, [time](Time each) { return std::abs(each - time) <= kSameKey; });
			keys.times.push_back(time);
			written = keys.times;
		}
	}
	if (Error e = store(entry, time, value)) {
		return e;
	}
	if (first) {
		// The host can report success and hold no key. It takes one a millisecond later.
		for (int attempt = 0; attempt < 6 && ParameterApiV1(host_.suites()).keyCount(entry.handle, count).ok() && count == 0; ++attempt) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1 << attempt));
			if (Error e = store(entry, time, value)) {
				return e;
			}
		}
		// The key the host adds can stand at the same time with the old value.
		if (Error e = store(entry, time, value)) {
			return e;
		}
	}
	if (!written.empty()) {
		dropAddedKeys(entry, written);
	}
	return Error::none();
}

void ParamSet::dropAddedKeys(const Entry& entry, const std::vector<Time>& written) const
{
	const ParameterApiV1 api(host_.suites());
	const HostInstance::WriteScope writing(host_, entry.declaration.id);
	// The host can also lose the deletion, so the count is read again.
	for (int attempt = 0; attempt < 3; ++attempt) {
		unsigned count = 0;
		if (!api.keyCount(entry.handle, count).ok() || count <= written.size()) {
			return;
		}
		std::vector<Time> added;
		for (unsigned i = 0; i < count; ++i) {
			Time at = 0;
			if (api.keyTime(entry.handle, i, at).ok() && std::none_of(written.begin(), written.end(), [at](Time each) { return std::abs(each - at) <= kSameKey; })) {
				added.push_back(at);
			}
		}
		for (const Time at : added) {
			static_cast<void>(api.deleteKey(entry.handle, at));
		}
	}
	host_.logOnce("The host keeps a keyframe it added to \"" + entry.declaration.name + "\"");
}

Error ParamSet::read(ParameterId id, std::optional<Time> time, Value& out) const
{
	const Entry* entry = nullptr;
	Error e = present(id, entry);
	if (entry == nullptr) {
		return e;
	}
	if (!paramHasValue(entry->declaration.type)) {
		return Error::make(ErrorCode::Unsupported, "The parameter has no value of its own").with("parameter", entry->declaration.name);
	}
	if (!e) {
		e = fetch(*entry, time, out);
	}
	if (!e) {
		followProject(*entry, out);
	}
	if (e) {
		out = declaredDefault(entry->declaration);
		// An absent parameter reads as its default, which is no failure.
		return entry->handle == nullptr ? Error::none() : e.with("parameter", entry->declaration.name);
	}
	for (ParamObserver* observer : observers_) {
		observer->afterRead(entry->declaration, time, out);
	}
	return Error::none();
}

void ParamSet::followProject(const Entry& entry, Value& value) const
{
	const ParamDeclaration& d = entry.declaration;
	if (d.defaultCoordinates != CoordinateSystem::Normalised) {
		return;
	}
	PlacedDefault placed;
	{
		std::lock_guard<std::mutex> lock(placedMutex_);
		const auto known = placed_.find(d.name);
		if (known == placed_.end() || known->second.values.empty()) {
			return;
		}
		placed = known->second;
	}
	const Point2D size = host_.time().projectSize();
	unsigned keys = 0;
	if (!outgrew(size, placed.size) || !sameNumbers(detail::valueNumbers(value), placed.values) || ParameterApiV1(host_.suites()).keyCount(entry.handle, keys) || keys > 0) {
		return;
	}
	value = valueOfNumbers(placedValues(d, defaultFractions(d), size, host_.time().projectOffset()));
}

Error ParamSet::placeDefaults(PlacedDefaults& placed, bool& changed)
{
	const Point2D size = host_.time().projectSize();
	const Point2D offset = host_.time().projectOffset();
	changed = false;
	if (!(size.x > 0.0 && size.y > 0.0)) {
		return Error::none();
	}
	{
		std::lock_guard<std::mutex> lock(placedMutex_);
		placed_ = placed;
	}
	for (const Entry& entry : entries_) {
		const ParamDeclaration& d = entry.declaration;
		if (d.defaultCoordinates != CoordinateSystem::Normalised) {
			continue;
		}
		const auto known = placed.find(d.name);
		if (known != placed.end() && (known->second.values.empty() || !outgrew(size, known->second.size))) {
			continue;
		}
		Value current;
		unsigned keys = 0;
		if (read(d.id, std::nullopt, current)) {
			continue;
		}
		keyCount({d.name, d.id}, keys);
		const std::vector<double> fractions = defaultFractions(d);
		std::vector<double> target = placedValues(d, fractions, size, offset);
		PlacedDefault now{size, {}};
		// A read of a converted value that nobody changed already gives the target.
		if (keys == 0 && sameNumbers(detail::valueNumbers(current), known == placed.end() ? fractions : target)) {
			if (Error e = write(d.id, std::nullopt, valueOfNumbers(target))) {
				return e;
			}
			now.values = std::move(target);
		}
		placed[d.name] = std::move(now);
		changed = true;
	}
	std::lock_guard<std::mutex> lock(placedMutex_);
	placed_ = placed;
	return Error::none();
}

Error ParamSet::write(ParameterId id, std::optional<Time> time, Value value)
{
	const Entry* entry = nullptr;
	if (Error e = writable(id, entry)) {
		return e;
	}
	for (ParamObserver* observer : observers_) {
		bool answered = false;
		if (Error e = observer->beforeWrite(entry->declaration, time, value, answered)) {
			return e;
		}
		if (answered) {
			return Error::none();
		}
	}
	const std::optional<Time> at = paramAnimates(entry->declaration, host_.profile()) ? time : std::nullopt;
	if (Error e = at ? storeKey(*entry, *at, value) : store(*entry, at, value)) {
		return e.with("parameter", entry->declaration.name);
	}
	noteWrite(id, at, value);
	for (ParamObserver* observer : observers_) {
		observer->afterWrite(entry->declaration, time, value);
	}
	return Error::none();
}

void ParamSet::noteWrite(ParameterId id, std::optional<Time> time, const Value& value)
{
	if (!host_.profile().has(Quirk::OutsideWritesNotSaved)) {
		return;
	}
	const bool outside = HostInstance::threadPhase() == Phase::None;
	{
		std::lock_guard<std::mutex> lock(outsideMutex_);
		auto& writes = outside_[id];
		std::erase_if(writes, [&](const auto& write) { return write.first == time; });
		if (outside) {
			writes.emplace_back(time, value);
		}
	}
	if (outside) {
		host_.requestSync();
	}
}

void ParamSet::repeatOutsideWrites()
{
	decltype(outside_) writes;
	{
		std::lock_guard<std::mutex> lock(outsideMutex_);
		writes.swap(outside_);
	}
	for (const auto& [id, values] : writes) {
		const Entry* entry = find(id);
		for (const auto& [time, value] : values) {
			if (const Error e = store(*entry, time, value)) {
				host_.log().warning("A value set outside an action may be missing from the saved project: " + e.describe());
			}
		}
	}
}

void ParamSet::forgetOutsideWrites(std::string_view name)
{
	if (const ParamDeclaration* changed = declaration(name)) {
		std::lock_guard<std::mutex> lock(outsideMutex_);
		outside_.erase(changed->id);
	}
}

Error ParamSet::derivative(const ParamHandle& param, Time time, std::vector<double>& out) const
{
	const Entry* entry = nullptr;
	if (Error e = present(param.id, entry)) {
		return e;
	}
	const int dimensions = paramDimensions(entry->hostType);
	if (dimensions == 0 || paramIsInteger(entry->hostType)) {
		return Error::make(ErrorCode::Unsupported, "Only a double or a color has a derivative").with("parameter", param.name);
	}
	std::array<double, 4> v{};
	if (Error e = perDimension(v, dimensions, [&](auto&... n) { return ParameterApiV1(host_.suites()).derivative(entry->handle, time, &n...); })) {
		return e;
	}
	out.assign(v.begin(), v.begin() + dimensions);
	return Error::none();
}

Error ParamSet::integral(const ParamHandle& param, Time from, Time to, std::vector<double>& out) const
{
	const Entry* entry = nullptr;
	if (Error e = present(param.id, entry)) {
		return e;
	}
	const int dimensions = paramDimensions(entry->hostType);
	if (dimensions == 0 || paramIsInteger(entry->hostType)) {
		return Error::make(ErrorCode::Unsupported, "Only a double or a color has an integral").with("parameter", param.name);
	}
	std::array<double, 4> v{};
	if (Error e = perDimension(v, dimensions, [&](auto&... n) { return ParameterApiV1(host_.suites()).integral(entry->handle, from, to, &n...); })) {
		return e;
	}
	out.assign(v.begin(), v.begin() + dimensions);
	return Error::none();
}

Error ParamSet::keyCount(const ParamHandle& param, unsigned& out) const
{
	out = 0;
	const Entry* entry = nullptr;
	if (Error e = present(param.id, entry)) {
		return e;
	}
	return ParameterApiV1(host_.suites()).keyCount(entry->handle, out);
}

Error ParamSet::keyTimes(const ParamHandle& param, std::vector<Time>& out) const
{
	out.clear();
	unsigned count = 0;
	if (Error e = keyCount(param, count)) {
		return e;
	}
	for (unsigned i = 0; i < count; ++i) {
		Time time = 0;
		if (Error e = ParameterApiV1(host_.suites()).keyTime(raw(param), i, time)) {
			return e;
		}
		out.push_back(time);
	}
	return Error::none();
}

Error ParamSet::deleteKey(const ParamHandle& param, Time time)
{
	const Entry* entry = nullptr;
	if (Error e = writable(param.id, entry)) {
		return e;
	}
	const HostInstance::WriteScope writing(host_, param.id);
	return ParameterApiV1(host_.suites()).deleteKey(entry->handle, time);
}

Error ParamSet::deleteAllKeys(const ParamHandle& param)
{
	const Entry* entry = nullptr;
	if (Error e = writable(param.id, entry)) {
		return e;
	}
	const HostInstance::WriteScope writing(host_, param.id);
	return ParameterApiV1(host_.suites()).deleteAllKeys(entry->handle);
}

Error ParamSet::writeKeys(const ParamHandle& param, const std::vector<std::pair<Time, Value>>& keys)
{
	const Entry* entry = nullptr;
	if (Error e = present(param.id, entry)) {
		return e;
	}
	if (!paramAnimates(entry->declaration, host_.profile())) {
		return Error::make(ErrorCode::Unsupported, "The parameter does not animate").with("parameter", entry->declaration.name);
	}
	const Edit undo(*this, entry->declaration.label.empty() ? entry->declaration.name : entry->declaration.label);
	if (Error e = deleteAllKeys(param)) {
		return e;
	}
	for (const auto& [time, value] : keys) {
		if (Error e = write(param.id, time, value)) {
			return e;
		}
	}
	return Error::none();
}

Error ParamSet::copy(const ParamHandle& to, const ParamHandle& from, Time offset)
{
	const ParamDeclaration* source = declaration(from.id);
	const ParamDeclaration* target = declaration(to.id);
	if (source == nullptr || target == nullptr || source->type != target->type) {
		return Error::make(ErrorCode::InvalidParameter, "A copy needs two parameters of one type").with("from", from.name).with("to", to.name);
	}
	std::vector<Time> times;
	if (Error e = keyTimes(from, times)) {
		return e;
	}
	// Every value is read before a key goes, so a parameter can be copied onto itself.
	std::vector<Value> values(std::max<std::size_t>(times.size(), 1));
	for (std::size_t i = 0; i < values.size(); ++i) {
		if (Error e = read(from.id, times.empty() ? std::nullopt : std::optional<Time>(times[i]), values[i])) {
			return e;
		}
	}
	if (Error e = deleteAllKeys(to)) {
		return e;
	}
	for (std::size_t i = 0; i < values.size(); ++i) {
		if (Error e = write(to.id, times.empty() ? std::nullopt : std::optional<Time>(times[i] + offset), std::move(values[i]))) {
			return e;
		}
	}
	return Error::none();
}

Error ParamSet::curveValue(const ParametricParam& param, int curve, Time time, double position, double& out) const
{
	const Entry* entry = nullptr;
	Error e = present(param.id, entry);
	if (entry == nullptr) {
		return e;
	}
	if (curve < 0 || curve >= entry->declaration.curves) {
		return Error::make(ErrorCode::BadIndex, "The parameter has no such curve").with("parameter", param.name).with("curve", std::to_string(curve));
	}
	if (e) {
		out = declaredCurve(entry->declaration, curve, position);
		return Error::none();
	}
	return ParametricApiV1(host_.suites()).value(entry->handle, curve, time, position, out);
}

Error ParamSet::curvePoints(const ParametricParam& param, int curve, Time time, std::vector<Point2D>& out) const
{
	out.clear();
	const Entry* entry = nullptr;
	if (Error e = present(param.id, entry)) {
		return e;
	}
	const ParametricApiV1 api(host_.suites());
	int count = 0;
	if (Error e = api.pointCount(entry->handle, curve, time, count)) {
		return e;
	}
	for (int i = 0; i < count; ++i) {
		Point2D point;
		if (Error e = api.point(entry->handle, curve, time, i, point)) {
			return e;
		}
		out.push_back(point);
	}
	return Error::none();
}

Error ParamSet::addCurvePoint(const ParametricParam& param, int curve, Time time, Point2D point, bool addKey)
{
	const Entry* entry = nullptr;
	if (Error e = writable(param.id, entry)) {
		return e;
	}
	const HostInstance::WriteScope writing(host_, param.id);
	return ParametricApiV1(host_.suites()).addPoint(entry->handle, curve, time, point, addKey);
}

Error ParamSet::setCurvePoint(const ParametricParam& param, int curve, Time time, int index, Point2D point, bool addKey)
{
	const Entry* entry = nullptr;
	if (Error e = writable(param.id, entry)) {
		return e;
	}
	const HostInstance::WriteScope writing(host_, param.id);
	return ParametricApiV1(host_.suites()).setPoint(entry->handle, curve, time, index, point, addKey);
}

Error ParamSet::deleteCurvePoint(const ParametricParam& param, int curve, int index)
{
	const Entry* entry = nullptr;
	if (Error e = writable(param.id, entry)) {
		return e;
	}
	const HostInstance::WriteScope writing(host_, param.id);
	return ParametricApiV1(host_.suites()).deletePoint(entry->handle, curve, index);
}

Error ParamSet::deleteCurvePoints(const ParametricParam& param, int curve)
{
	const Entry* entry = nullptr;
	if (Error e = writable(param.id, entry)) {
		return e;
	}
	const HostInstance::WriteScope writing(host_, param.id);
	return ParametricApiV1(host_.suites()).deleteAllPoints(entry->handle, curve);
}

Error ParamSet::changeControl(ParameterId id, ParamControlChange change)
{
	const Entry* entry = nullptr;
	if (Error e = present(id, entry)) {
		return e;
	}
	if (change.options && (host_.profile().has(Quirk::NoDynamicChoices) || host_.profile().has(Quirk::ChoiceOptionsFrozenAfterDescribe))) {
		return Error::make(ErrorCode::Unsupported, "This host cannot change choice options after describe").with("parameter", entry->declaration.name);
	}
	for (ParamObserver* observer : observers_) {
		bool answered = false;
		if (Error e = observer->beforeControlChange(entry->declaration, change, answered)) {
			return e;
		}
		if (answered) {
			return Error::none();
		}
	}
	if (Error e = applyControl(*entry, change)) {
		return e;
	}
	for (ParamObserver* observer : observers_) {
		observer->afterControlChange(entry->declaration, change);
	}
	return Error::none();
}

Error ParamSet::applyControl(const Entry& entry, const ParamControlChange& change) const
{
	const Properties<ParamOwner> props(entry.properties);
	Error e;
	if (change.label) {
		e = props.set(prop::param::kLabel, sanitizeLabel(*change.label, true));
	}
	if (!e && change.secret) {
		e = props.set(prop::param::kSecret, *change.secret);
	}
	if (!e && change.enabled) {
		e = props.set(prop::param::kEnabled, *change.enabled);
	}
	if (!e && change.options) {
		e = applyOptions(entry, *change.options);
	}
	if (!e && change.range) {
		e = applyRange(entry, *change.range);
	}
	return e;
}

Error ParamSet::applyOptions(const Entry& entry, const std::vector<ChoiceEntry>& options) const
{
	std::vector<std::string> labels;
	std::vector<std::string> values;
	for (const ChoiceEntry& option : options) {
		labels.push_back(sanitizeLabel(option.label.empty() ? option.value : option.label, true));
		values.push_back(option.value);
	}
	const Properties<ParamOwner> props(entry.properties);
	if (Error e = props.set(prop::param::kChoiceOptions, labels)) {
		return e;
	}
	return entry.hostType == ParamType::StrChoice ? props.set(prop::param::kChoiceEnum, values) : Error::none();
}

Error ParamSet::applyRange(const Entry& entry, const ParamControlChange::Range& range) const
{
	const auto number = [&](const char* name, double value, int index) { return paramIsInteger(entry.hostType) ? entry.properties.setInt(name, whole(value), index) : entry.properties.setDouble(name, value, index); };
	for (int i = 0; i < paramDimensions(entry.hostType); ++i) {
		const auto n = static_cast<std::size_t>(i);
		if (n < range.low.size()) {
			if (Error e = number(range.display ? kOfxParamPropDisplayMin : kOfxParamPropMin, range.low[n], i)) {
				return e;
			}
		}
		if (n < range.high.size()) {
			if (Error e = number(range.display ? kOfxParamPropDisplayMax : kOfxParamPropMax, range.high[n], i)) {
				return e;
			}
		}
	}
	return Error::none();
}

Error ParamSet::setLabel(const ParamHandle& param, const std::string& label)
{
	ParamControlChange change;
	change.label = label;
	return changeControl(param.id, std::move(change));
}

Error ParamSet::setSecret(const ParamHandle& param, bool secret)
{
	ParamControlChange change;
	change.secret = secret;
	return changeControl(param.id, std::move(change));
}

Error ParamSet::setEnabled(const ParamHandle& param, bool enabled)
{
	ParamControlChange change;
	change.enabled = enabled;
	return changeControl(param.id, std::move(change));
}

Error ParamSet::setFlags(const ParamHandle& param, bool secret, bool enabled)
{
	ParamControlChange change;
	change.secret = secret;
	change.enabled = enabled;
	return changeControl(param.id, std::move(change));
}

Error ParamSet::label(const ParamHandle& param, std::string& out) const
{
	const Entry* entry = nullptr;
	if (Error e = present(param.id, entry)) {
		return e;
	}
	const std::string& declared = entry->declaration.label;
	ParamControlChange read;
	read.label = entry->properties.getString(kOfxPropLabel, declared.empty() ? entry->declaration.name : declared, 0);
	for (ParamObserver* observer : observers_) {
		observer->afterControlRead(entry->declaration, read);
	}
	out = std::move(read.label).value_or(std::string());
	return Error::none();
}

Error ParamSet::flags(const ParamHandle& param, bool& secret, bool& enabled) const
{
	const Entry* entry = nullptr;
	if (Error e = present(param.id, entry)) {
		return e;
	}
	ParamControlChange read;
	read.secret = entry->properties.getInt(kOfxParamPropSecret, 0, 0) != 0;
	read.enabled = entry->properties.getInt(kOfxParamPropEnabled, 1, 0) != 0;
	for (ParamObserver* observer : observers_) {
		observer->afterControlRead(entry->declaration, read);
	}
	secret = read.secret.value_or(false);
	enabled = read.enabled.value_or(true);
	return Error::none();
}

Error ParamSet::setOptions(const ParamHandle& param, const std::vector<ChoiceEntry>& options)
{
	ParamControlChange change;
	change.options = options;
	return changeControl(param.id, std::move(change));
}

Error ParamSet::writeRange(ParameterId id, bool display, std::vector<double> low, std::vector<double> high)
{
	ParamControlChange change;
	change.range = ParamControlChange::Range{std::move(low), std::move(high), display};
	return changeControl(id, std::move(change));
}

void ParamSet::readInto(RenderSnapshotBuilder& builder, Time time) const
{
	for (const Entry& entry : entries_) {
		const ParamDeclaration& d = entry.declaration;
		if (paramHasValue(d.type)) {
			Value value;
			if (Error e = read(d.id, time, value)) {
				host_.log().warning("A parameter read failed, and the render uses its default: " + e.describe());
			}
			builder.set(d.id, std::move(value));
			continue;
		}
		if (d.type != ParamType::Parametric) {
			continue;
		}
		const ParametricParam param{{d.name, d.id}};
		std::vector<std::vector<double>> curves(static_cast<std::size_t>(d.curves));
		for (int curve = 0; curve < d.curves; ++curve) {
			std::vector<double>& samples = curves[static_cast<std::size_t>(curve)];
			samples.reserve(static_cast<std::size_t>(d.curveSamples));
			for (int i = 0; i < d.curveSamples; ++i) {
				const double position = d.curveRange.x + (d.curveRange.y - d.curveRange.x) * i / (d.curveSamples - 1);
				double value = position;
				if (Error e = curveValue(param, curve, time, position, value)) {
					value = declaredCurve(d, curve, position);
				}
				samples.push_back(value);
			}
		}
		builder.setExtra(curveSamplesKey(d.name), encodeCurveSamples(d.curveRange, curves));
	}
}

OFXGRIP_NAMESPACE_END
