// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/minihost/ParamImpl.hpp>

#include <algorithm>
#include <cstdarg>
#include <cstring>

OFXGRIP_NAMESPACE_BEGIN
namespace minihost {

bool ParamSet::copyIsNoOp = false;

Param::Param(std::string name, std::string type) : name_(std::move(name)), type_(std::move(type))
{
	props_.setString(kOfxPropName, name_);
	props_.setString(kOfxParamPropType, type_);
	props_.setString(kOfxPropType, kOfxTypeParameter);
	props_.setInt(kOfxParamPropSecret, 0);
	props_.setInt(kOfxParamPropEnabled, 1);
	props_.setInt(kOfxParamPropPersistant, 1);
	props_.setInt(kOfxParamPropEvaluateOnChange, 1);
	props_.setInt(kOfxParamPropCanUndo, 1);
	props_.setInt(kOfxParamPropAnimates, isString() || isBytes() || isParametric() || type_ == kOfxParamTypeBoolean || type_ == kOfxParamTypeChoice || type_ == kOfxParamTypeGroup || type_ == kOfxParamTypePage || type_ == kOfxParamTypePushButton ? 0 : 1);
	props_.setInt(kOfxParamPropIsAnimating, 0);
	props_.setInt(kOfxParamPropIsAutoKeying, 0);
	numeric_.assign(static_cast<std::size_t>(dimensions()), 0.0);
}

int Param::dimensions() const noexcept
{
	if (type_ == kOfxParamTypeDouble || type_ == kOfxParamTypeInteger || type_ == kOfxParamTypeBoolean || type_ == kOfxParamTypeChoice) {
		return 1;
	}
	if (type_ == kOfxParamTypeDouble2D || type_ == kOfxParamTypeInteger2D) {
		return 2;
	}
	if (type_ == kOfxParamTypeDouble3D || type_ == kOfxParamTypeInteger3D || type_ == kOfxParamTypeRGB) {
		return 3;
	}
	if (type_ == kOfxParamTypeRGBA) {
		return 4;
	}
	return 0;
}

bool Param::isInteger() const noexcept
{
	return type_ == kOfxParamTypeInteger || type_ == kOfxParamTypeInteger2D || type_ == kOfxParamTypeInteger3D || type_ == kOfxParamTypeBoolean || type_ == kOfxParamTypeChoice;
}

bool Param::isString() const noexcept
{
	return type_ == kOfxParamTypeString || type_ == kOfxParamTypeCustom || type_ == kOfxParamTypeStrChoice;
}

bool Param::isBytes() const noexcept
{
	return type_ == kOfxParamTypeBytes;
}

bool Param::isParametric() const noexcept
{
	return type_ == kOfxParamTypeParametric;
}

bool Param::animates() const
{
	return props_.getInt(kOfxParamPropAnimates, 0) != 0;
}

std::unique_ptr<Param> Param::instantiate() const
{
	auto out = std::make_unique<Param>(name_, type_);
	out->props_.copyValuesFrom(props_);
	out->props_.setString(kOfxPropType, kOfxTypeParameterInstance);
	if (isString()) {
		out->text_ = props_.getString(kOfxParamPropDefault, "");
	} else if (isBytes()) {
		if (const auto* bytes = static_cast<const OfxBytes*>(props_.getPointer(kOfxParamPropDefault)); bytes != nullptr && bytes->data != nullptr) {
			out->text_.assign(reinterpret_cast<const char*>(bytes->data), bytes->length);
		}
	} else if (isParametric()) {
		std::lock_guard<std::mutex> lock(mutex_);
		out->curves_ = curves_;
	} else {
		std::vector<double> def = props_.getDoubles(kOfxParamPropDefault);
		def.resize(static_cast<std::size_t>(dimensions()), 0.0);
		out->numeric_ = def;
	}
	return out;
}

void Param::copyValueFrom(const Param& other)
{
	if (&other == this) {
		return;
	}
	const std::scoped_lock lock(mutex_, other.mutex_);
	numeric_ = other.numeric_;
	text_ = other.text_;
	numericKeys_ = other.numericKeys_;
	textKeys_ = other.textKeys_;
	curves_ = other.curves_;
}

std::vector<double> Param::numericValueAt(Time time) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (numericKeys_.empty()) {
		return numeric_;
	}
	auto upper = numericKeys_.upper_bound(time);
	if (upper == numericKeys_.begin()) {
		return upper->second;
	}
	auto lower = std::prev(upper);
	if (upper == numericKeys_.end() || isInteger()) {
		return lower->second;
	}
	const double t = (time - lower->first) / (upper->first - lower->first);
	std::vector<double> out = lower->second;
	for (std::size_t i = 0; i < out.size() && i < upper->second.size(); ++i) {
		out[i] = lower->second[i] + (upper->second[i] - lower->second[i]) * t;
	}
	return out;
}

std::string Param::stringValueAt(Time time) const
{
	Time leftTime = 0;
	Time rightTime = 0;
	std::string left;
	std::string right;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (textKeys_.empty()) {
			return text_;
		}
		auto upper = textKeys_.upper_bound(time);
		if (upper == textKeys_.begin()) {
			return upper->second;
		}
		auto lower = std::prev(upper);
		if (upper == textKeys_.end() || lower->first == time || type_ != kOfxParamTypeCustom) {
			return lower->second;
		}
		leftTime = lower->first;
		rightTime = upper->first;
		left = lower->second;
		right = upper->second;
	}
	// A custom parameter between two keys asks the plug-in, as OpenFX hosts do.
	auto* interpolate = reinterpret_cast<OfxCustomParamInterpFuncV1*>(props_.getPointer(kOfxParamPropCustomInterpCallbackV1));
	if (interpolate == nullptr || owner_ == nullptr) {
		return left;
	}
	PropSet in;
	PropSet out;
	in.setString(kOfxPropName, name_);
	in.setDouble(kOfxPropTime, time);
	in.setStrings(kOfxParamPropCustomValue, {left, right});
	in.setDoubles(kOfxParamPropInterpolationTime, {leftTime, rightTime});
	in.setDouble(kOfxParamPropInterpolationAmount, (time - leftTime) / (rightTime - leftTime));
	out.setString(kOfxParamPropCustomValue, left);
	if (interpolate(owner_->handle(), in.handle(), out.handle()) != kOfxStatOK) {
		return left;
	}
	return out.getString(kOfxParamPropCustomValue, left);
}

void Param::setNumericValue(const std::vector<double>& value)
{
	std::lock_guard<std::mutex> lock(mutex_);
	numeric_ = value;
	numeric_.resize(static_cast<std::size_t>(dimensions()), 0.0);
	numericKeys_.clear();
}

void Param::setNumericValueAt(Time time, const std::vector<double>& value)
{
	if (!animates()) {
		setNumericValue(value);
		return;
	}
	std::lock_guard<std::mutex> lock(mutex_);
	std::vector<double> v = value;
	v.resize(static_cast<std::size_t>(dimensions()), 0.0);
	numericKeys_[time] = v;
	numeric_ = v;
}

void Param::setStringValue(const std::string& value)
{
	std::lock_guard<std::mutex> lock(mutex_);
	text_ = value;
	textKeys_.clear();
}

void Param::setStringValueAt(Time time, const std::string& value)
{
	if (!animates()) {
		setStringValue(value);
		return;
	}
	std::lock_guard<std::mutex> lock(mutex_);
	textKeys_[time] = value;
	text_ = value;
}

int Param::keyCount() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return static_cast<int>(isString() ? textKeys_.size() : numericKeys_.size());
}

std::vector<Time> Param::keyTimes() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	std::vector<Time> out;
	if (isString()) {
		for (const auto& [t, v] : textKeys_) {
			out.push_back(t);
		}
	} else {
		for (const auto& [t, v] : numericKeys_) {
			out.push_back(t);
		}
	}
	return out;
}

void Param::deleteKey(Time time)
{
	std::lock_guard<std::mutex> lock(mutex_);
	numericKeys_.erase(time);
	textKeys_.erase(time);
}

void Param::deleteAllKeys()
{
	std::lock_guard<std::mutex> lock(mutex_);
	numericKeys_.clear();
	textKeys_.clear();
}

std::vector<Point2D> Param::curve(int index) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto it = curves_.find(index);
	return it == curves_.end() ? std::vector<Point2D>() : it->second;
}

void Param::setCurve(int index, std::vector<Point2D> points)
{
	std::stable_sort(points.begin(), points.end(), [](const Point2D& a, const Point2D& b) { return a.x < b.x; });
	std::lock_guard<std::mutex> lock(mutex_);
	curves_[index] = std::move(points);
}

int Param::curveCount() const
{
	return props_.getInt(kOfxParamPropParametricDimension, 1);
}

double Param::curveValueAt(int index, double position) const
{
	const std::vector<Point2D> points = curve(index);
	if (points.empty()) {
		return position;
	}
	const auto upper = std::upper_bound(points.begin(), points.end(), position, [](double x, const Point2D& p) { return x < p.x; });
	if (upper == points.begin()) {
		return points.front().y;
	}
	const Point2D& a = *std::prev(upper);
	if (upper == points.end()) {
		return a.y;
	}
	return a.y + (upper->y - a.y) * (position - a.x) / (upper->x - a.x);
}

Param* ParamSet::define(const std::string& type, const std::string& name)
{
	if (find(name) != nullptr) {
		return nullptr;
	}
	params_.push_back(std::make_unique<Param>(name, type));
	params_.back()->setOwner(this);
	return params_.back().get();
}

Param* ParamSet::find(const std::string& name) const noexcept
{
	for (const auto& p : params_) {
		if (p->name() == name) {
			return p.get();
		}
	}
	return nullptr;
}

std::unique_ptr<ParamSet> ParamSet::instantiate() const
{
	auto out = std::make_unique<ParamSet>();
	for (const auto& p : params_) {
		out->params_.push_back(p->instantiate());
		out->params_.back()->setOwner(out.get());
	}
	return out;
}

namespace {

struct ParamSuite {
	static OfxStatus paramDefine(OfxParamSetHandle set, const char* type, const char* name, OfxPropertySetHandle* props)
	{
		if (set == nullptr || type == nullptr || name == nullptr) {
			return kOfxStatErrBadHandle;
		}
		Param* p = ParamSet::from(set)->define(type, name);
		if (p == nullptr) {
			return kOfxStatErrExists;
		}
		if (props != nullptr) {
			*props = p->props().handle();
		}
		return kOfxStatOK;
	}
	static OfxStatus paramGetHandle(OfxParamSetHandle set, const char* name, OfxParamHandle* param, OfxPropertySetHandle* props)
	{
		if (set == nullptr || name == nullptr) {
			return kOfxStatErrBadHandle;
		}
		Param* p = ParamSet::from(set)->find(name);
		if (p == nullptr) {
			return kOfxStatErrUnknown;
		}
		*param = p->handle();
		if (props != nullptr) {
			*props = p->props().handle();
		}
		return kOfxStatOK;
	}
	static OfxStatus paramSetGetPropertySet(OfxParamSetHandle set, OfxPropertySetHandle* props)
	{
		if (set == nullptr) {
			return kOfxStatErrBadHandle;
		}
		*props = ParamSet::from(set)->props().handle();
		return kOfxStatOK;
	}
	static OfxStatus paramGetPropertySet(OfxParamHandle param, OfxPropertySetHandle* props)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		*props = Param::from(param)->props().handle();
		return kOfxStatOK;
	}
	static OfxStatus readInto(Param* p, Time time, va_list& args)
	{
		if (p->isBytes()) {
			OfxBytes* out = va_arg(args, OfxBytes*);
			static thread_local std::string scratch;
			scratch = p->stringValueAt(time);
			*out = {reinterpret_cast<const unsigned char*>(scratch.data()), scratch.size()};
			return kOfxStatOK;
		}
		if (p->isString()) {
			char** out = va_arg(args, char**);
			// The pointer must stay valid until the next write; the Param keeps the string.
			static thread_local std::string scratch;
			scratch = p->stringValueAt(time);
			*out = const_cast<char*>(scratch.c_str());
			return kOfxStatOK;
		}
		const std::vector<double> v = p->numericValueAt(time);
		const int dims = p->dimensions();
		if (dims == 0) {
			return kOfxStatErrUnsupported;
		}
		for (int i = 0; i < dims; ++i) {
			if (p->isInteger()) {
				int* out = va_arg(args, int*);
				*out = static_cast<int>(v[static_cast<std::size_t>(i)]);
			} else {
				double* out = va_arg(args, double*);
				*out = v[static_cast<std::size_t>(i)];
			}
		}
		return kOfxStatOK;
	}
	static OfxStatus paramGetValue(OfxParamHandle param, ...)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		va_list args;
		va_start(args, param);
		const OfxStatus st = readInto(Param::from(param), 0.0, args);
		va_end(args);
		return st;
	}
	static OfxStatus paramGetValueAtTime(OfxParamHandle param, OfxTime time, ...)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		va_list args;
		va_start(args, time);
		const OfxStatus st = readInto(Param::from(param), time, args);
		va_end(args);
		return st;
	}
	static bool isContinuous(const Param* p) { return p != nullptr && p->dimensions() > 0 && !p->isInteger(); }
	static OfxStatus paramGetDerivative(OfxParamHandle param, OfxTime time, ...)
	{
		Param* p = Param::from(param);
		if (!isContinuous(p)) {
			return kOfxStatErrUnsupported;
		}
		constexpr double kStep = 1e-4;
		const std::vector<double> before = p->numericValueAt(time - kStep);
		const std::vector<double> after = p->numericValueAt(time + kStep);
		va_list args;
		va_start(args, time);
		for (std::size_t i = 0; i < after.size(); ++i) {
			*va_arg(args, double*) = (after[i] - before[i]) / (2 * kStep);
		}
		va_end(args);
		return kOfxStatOK;
	}
	static OfxStatus paramGetIntegral(OfxParamHandle param, OfxTime time1, OfxTime time2, ...)
	{
		Param* p = Param::from(param);
		if (!isContinuous(p)) {
			return kOfxStatErrUnsupported;
		}
		// The value is linear between keyframes, so the trapezoids between them are exact.
		std::vector<Time> times{time1, time2};
		for (Time key : p->keyTimes()) {
			if (key > time1 && key < time2) {
				times.insert(times.end() - 1, key);
			}
		}
		std::vector<double> sum(static_cast<std::size_t>(p->dimensions()), 0.0);
		for (std::size_t t = 0; t + 1 < times.size(); ++t) {
			const std::vector<double> a = p->numericValueAt(times[t]);
			const std::vector<double> b = p->numericValueAt(times[t + 1]);
			for (std::size_t i = 0; i < sum.size(); ++i) {
				sum[i] += (a[i] + b[i]) * 0.5 * (times[t + 1] - times[t]);
			}
		}
		va_list args;
		va_start(args, time2);
		for (double value : sum) {
			*va_arg(args, double*) = value;
		}
		va_end(args);
		return kOfxStatOK;
	}
	static OfxStatus writeFrom(Param* p, bool timed, Time time, va_list& args)
	{
		if (p->isBytes()) {
			const OfxBytes* bytes = va_arg(args, const OfxBytes*);
			p->setStringValue(bytes != nullptr && bytes->data != nullptr ? std::string(reinterpret_cast<const char*>(bytes->data), bytes->length) : std::string());
			return kOfxStatOK;
		}
		if (p->isString()) {
			const char* s = va_arg(args, const char*);
			if (timed) {
				p->setStringValueAt(time, s ? s : "");
			} else {
				p->setStringValue(s ? s : "");
			}
			return kOfxStatOK;
		}
		const int dims = p->dimensions();
		if (dims == 0) {
			return kOfxStatErrUnsupported;
		}
		std::vector<double> v(static_cast<std::size_t>(dims), 0.0);
		for (int i = 0; i < dims; ++i) {
			if (p->isInteger()) {
				v[static_cast<std::size_t>(i)] = va_arg(args, int);
			} else {
				v[static_cast<std::size_t>(i)] = va_arg(args, double);
			}
		}
		if (timed && p->keyCount() == 0 && p->owner() != nullptr && p->owner()->firstKeyTime) {
			ParamSet& owner = *p->owner();
			if (owner.keysLost < 2) {
				owner.keysLost++;
				return kOfxStatOK;
			}
			const Time now = owner.firstKeyTime();
			p->setNumericValueAt(now, p->numericValueAt(now));
			if (now != time) {
				p->setNumericValueAt(time, v);
			}
			owner.keysLost = 0;
			owner.deletionsToLose = 1;
		} else if (timed) {
			p->setNumericValueAt(time, v);
		} else {
			p->setNumericValue(v);
		}
		return kOfxStatOK;
	}
	static void notifyPluginSet(Param* p, OfxStatus status)
	{
		if (status != kOfxStatOK || p->owner() == nullptr) {
			return;
		}
		if (p->owner()->pluginWriteObserver) {
			p->owner()->pluginWriteObserver(*p);
		}
		if (p->owner()->pluginSetObserver) {
			p->owner()->pluginSetObserver(p->name());
		}
	}
	static OfxStatus paramSetValue(OfxParamHandle param, ...)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		va_list args;
		va_start(args, param);
		const OfxStatus st = writeFrom(Param::from(param), false, 0.0, args);
		va_end(args);
		notifyPluginSet(Param::from(param), st);
		return st;
	}
	static OfxStatus paramSetValueAtTime(OfxParamHandle param, OfxTime time, ...)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		va_list args;
		va_start(args, time);
		const OfxStatus st = writeFrom(Param::from(param), true, time, args);
		va_end(args);
		notifyPluginSet(Param::from(param), st);
		return st;
	}
	static OfxStatus paramGetNumKeys(OfxParamHandle param, unsigned int* n)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		*n = static_cast<unsigned int>(Param::from(param)->keyCount());
		return kOfxStatOK;
	}
	static OfxStatus paramGetKeyTime(OfxParamHandle param, unsigned int index, OfxTime* time)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		const std::vector<Time> times = Param::from(param)->keyTimes();
		if (index >= times.size()) {
			return kOfxStatErrBadIndex;
		}
		*time = times[index];
		return kOfxStatOK;
	}
	static OfxStatus paramGetKeyIndex(OfxParamHandle param, OfxTime time, int direction, int* index)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		const std::vector<Time> times = Param::from(param)->keyTimes();
		for (std::size_t i = 0; i < times.size(); ++i) {
			if ((direction == 0 && times[i] == time) || (direction > 0 && times[i] > time)) {
				*index = static_cast<int>(i);
				return kOfxStatOK;
			}
			if (direction < 0 && times[i] >= time) {
				if (i == 0) {
					return kOfxStatFailed;
				}
				*index = static_cast<int>(i - 1);
				return kOfxStatOK;
			}
		}
		if (direction < 0 && !times.empty()) {
			*index = static_cast<int>(times.size() - 1);
			return kOfxStatOK;
		}
		return kOfxStatFailed;
	}
	static OfxStatus paramDeleteKey(OfxParamHandle param, OfxTime time)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		if (ParamSet* owner = Param::from(param)->owner(); owner != nullptr && owner->deletionsToLose > 0) {
			owner->deletionsToLose--;
			return kOfxStatOK;
		}
		Param::from(param)->deleteKey(time);
		return kOfxStatOK;
	}
	static OfxStatus paramDeleteAllKeys(OfxParamHandle param)
	{
		if (param == nullptr) {
			return kOfxStatErrBadHandle;
		}
		Param::from(param)->deleteAllKeys();
		return kOfxStatOK;
	}
	static OfxStatus paramCopy(OfxParamHandle to, OfxParamHandle from, OfxTime, const OfxRangeD*)
	{
		if (to == nullptr || from == nullptr) {
			return kOfxStatErrBadHandle;
		}
		if (ParamSet::copyIsNoOp) {
			return kOfxStatOK;  // Q-RESOLVE-006
		}
		Param* dst = Param::from(to);
		Param* src = Param::from(from);
		if (src->isString() || src->isBytes()) {
			dst->setStringValue(src->stringValueAt(0.0));
		} else {
			dst->setNumericValue(src->numericValueAt(0.0));
			for (Time t : src->keyTimes()) {
				dst->setNumericValueAt(t, src->numericValueAt(t));
			}
		}
		return kOfxStatOK;
	}
	static OfxStatus paramEditBegin(OfxParamSetHandle set, const char* name)
	{
		if (set == nullptr) {
			return kOfxStatErrBadHandle;
		}
		ParamSet::from(set)->editDepth++;
		ParamSet::from(set)->editNames.emplace_back(name ? name : "");
		return kOfxStatOK;
	}
	static OfxStatus paramEditEnd(OfxParamSetHandle set)
	{
		if (set == nullptr) {
			return kOfxStatErrBadHandle;
		}
		if (ParamSet::from(set)->editDepth > 0) {
			ParamSet::from(set)->editDepth--;
		}
		return kOfxStatOK;
	}
};

struct ParametricSuite {
	/*! The parameter when the handle and the curve are valid. */
	static OfxStatus find(OfxParamHandle handle, int curve, Param*& out)
	{
		out = Param::from(handle);
		if (out == nullptr || !out->isParametric()) {
			return kOfxStatErrBadHandle;
		}
		return curve < 0 || curve >= out->curveCount() ? kOfxStatErrBadIndex : kOfxStatOK;
	}
	static OfxStatus getValue(OfxParamHandle handle, int curve, OfxTime, double position, double* value)
	{
		Param* p = nullptr;
		if (const OfxStatus status = find(handle, curve, p); status != kOfxStatOK) {
			return status;
		}
		*value = p->curveValueAt(curve, position);
		return kOfxStatOK;
	}
	static OfxStatus getNControlPoints(OfxParamHandle handle, int curve, double, int* count)
	{
		Param* p = nullptr;
		if (const OfxStatus status = find(handle, curve, p); status != kOfxStatOK) {
			return status;
		}
		*count = static_cast<int>(p->curve(curve).size());
		return kOfxStatOK;
	}
	/*! Finds one control point and hands it with the whole curve to `edit`. */
	template <typename Edit>
	static OfxStatus withPoint(OfxParamHandle handle, int curve, int index, const Edit& edit)
	{
		Param* p = nullptr;
		if (const OfxStatus status = find(handle, curve, p); status != kOfxStatOK) {
			return status;
		}
		std::vector<Point2D> points = p->curve(curve);
		if (index < 0 || index >= static_cast<int>(points.size())) {
			return kOfxStatErrUnknown;
		}
		if (edit(points, points.begin() + index)) {
			p->setCurve(curve, std::move(points));
		}
		return kOfxStatOK;
	}
	static OfxStatus getNthControlPoint(OfxParamHandle handle, int curve, double, int index, double* key, double* value)
	{
		return withPoint(handle, curve, index, [&](std::vector<Point2D>&, auto point) {
			*key = point->x;
			*value = point->y;
			return false;
		});
	}
	static OfxStatus setNthControlPoint(OfxParamHandle handle, int curve, double, int index, double key, double value, bool)
	{
		return withPoint(handle, curve, index, [&](std::vector<Point2D>&, auto point) {
			*point = {key, value};
			return true;
		});
	}
	static OfxStatus addControlPoint(OfxParamHandle handle, int curve, double, double key, double value, bool)
	{
		Param* p = nullptr;
		if (const OfxStatus status = find(handle, curve, p); status != kOfxStatOK) {
			return status;
		}
		std::vector<Point2D> points = p->curve(curve);
		std::erase_if(points, [key](const Point2D& point) { return !(point.x < key) && !(key < point.x); });
		points.push_back({key, value});
		p->setCurve(curve, std::move(points));
		return kOfxStatOK;
	}
	static OfxStatus deleteControlPoint(OfxParamHandle handle, int curve, int index)
	{
		return withPoint(handle, curve, index, [&](std::vector<Point2D>& points, auto point) {
			points.erase(point);
			return true;
		});
	}
	static OfxStatus deleteAllControlPoints(OfxParamHandle handle, int curve)
	{
		Param* p = nullptr;
		if (const OfxStatus status = find(handle, curve, p); status != kOfxStatOK) {
			return status;
		}
		p->setCurve(curve, {});
		return kOfxStatOK;
	}
};

}  // namespace

const OfxParametricParameterSuiteV1* ParamSet::parametricSuite() noexcept
{
	static const OfxParametricParameterSuiteV1 s = {
	    &ParametricSuite::getValue, &ParametricSuite::getNControlPoints, &ParametricSuite::getNthControlPoint, &ParametricSuite::setNthControlPoint,
	    &ParametricSuite::addControlPoint, &ParametricSuite::deleteControlPoint, &ParametricSuite::deleteAllControlPoints,
	};
	return &s;
}

const OfxParameterSuiteV1* ParamSet::suite() noexcept
{
	static const OfxParameterSuiteV1 s = {
	    &ParamSuite::paramDefine, &ParamSuite::paramGetHandle, &ParamSuite::paramSetGetPropertySet, &ParamSuite::paramGetPropertySet,
	    &ParamSuite::paramGetValue, &ParamSuite::paramGetValueAtTime, &ParamSuite::paramGetDerivative, &ParamSuite::paramGetIntegral,
	    &ParamSuite::paramSetValue, &ParamSuite::paramSetValueAtTime, &ParamSuite::paramGetNumKeys, &ParamSuite::paramGetKeyTime,
	    &ParamSuite::paramGetKeyIndex, &ParamSuite::paramDeleteKey, &ParamSuite::paramDeleteAllKeys, &ParamSuite::paramCopy,
	    &ParamSuite::paramEditBegin, &ParamSuite::paramEditEnd,
	};
	return &s;
}

}  // namespace minihost
OFXGRIP_NAMESPACE_END
