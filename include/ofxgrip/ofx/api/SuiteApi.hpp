// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SuiteApi.hpp
	@brief One wrapper per OpenFX suite and version. Each has checked calls and the raw suite.

	Introduced in OfxGrip 0.5.0. A checked call returns an `Error` for a failed status, and
	`Unsupported` when the host lacks the suite or the function. `raw()` is the host's own table,
	null when the host does not vend it. `PropertySet` is the wrapper of the property suite. A
	wrapper holds one pointer, so it is made where it is used.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>
#include <ofxgrip/ofx/api/Suites.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The part every wrapper shares. */
template <typename Suite>
class SuiteApi {
public:
	explicit SuiteApi(const Suite* suite) noexcept : suite_(suite) {}
	const Suite* raw() const noexcept { return suite_; }
	bool available() const noexcept { return suite_ != nullptr; }

protected:
	template <auto Function, typename... Args>
	Error call(const char* name, Args... args) const
	{
		if (suite_ == nullptr || suite_->*Function == nullptr) {
			return Error::make(ErrorCode::Unsupported, "The host does not provide this call").with("call", name);
		}
		return statusToError((suite_->*Function)(args...), name);
	}

private:
	const Suite* suite_;
};

/*! `OfxImageEffectSuite` version 1. */
class ImageEffectApiV1 : public SuiteApi<OfxImageEffectSuiteV1> {
public:
	explicit ImageEffectApiV1(const Suites& suites) : SuiteApi(suites.imageEffect) {}
	Error propertySet(OfxImageEffectHandle effect, OfxPropertySetHandle& out) const { return call<&OfxImageEffectSuiteV1::getPropertySet>("getPropertySet", effect, &out); }
	Error paramSet(OfxImageEffectHandle effect, OfxParamSetHandle& out) const { return call<&OfxImageEffectSuiteV1::getParamSet>("getParamSet", effect, &out); }
	Error defineClip(OfxImageEffectHandle descriptor, const std::string& name, OfxPropertySetHandle& out) const { return call<&OfxImageEffectSuiteV1::clipDefine>("clipDefine", descriptor, name.c_str(), &out); }
	Error clip(OfxImageEffectHandle effect, const std::string& name, OfxImageClipHandle& out, OfxPropertySetHandle* properties = nullptr) const { return call<&OfxImageEffectSuiteV1::clipGetHandle>("clipGetHandle", effect, name.c_str(), &out, properties); }
	Error clipPropertySet(OfxImageClipHandle clip, OfxPropertySetHandle& out) const { return call<&OfxImageEffectSuiteV1::clipGetPropertySet>("clipGetPropertySet", clip, &out); }
	/*! The caller releases the image with `releaseImage`, or holds it in a `HostImage`. */
	Error image(OfxImageClipHandle clip, Time time, const OfxRectD* region, OfxPropertySetHandle& out) const { return call<&OfxImageEffectSuiteV1::clipGetImage>("clipGetImage", clip, time, region, &out); }
	Error releaseImage(OfxPropertySetHandle image) const { return call<&OfxImageEffectSuiteV1::clipReleaseImage>("clipReleaseImage", image); }
	/*! In the host's canonical units. */
	Error clipRegionOfDefinition(OfxImageClipHandle clip, Time time, RectD& out) const;
	bool abortRequested(OfxImageEffectHandle effect) const { return raw() != nullptr && raw()->abort != nullptr && raw()->abort(effect) != 0; }
	Error allocateMemory(OfxImageEffectHandle effect, std::size_t bytes, OfxImageMemoryHandle& out) const { return call<&OfxImageEffectSuiteV1::imageMemoryAlloc>("imageMemoryAlloc", effect, bytes, &out); }
	Error freeMemory(OfxImageMemoryHandle memory) const { return call<&OfxImageEffectSuiteV1::imageMemoryFree>("imageMemoryFree", memory); }
	Error lockMemory(OfxImageMemoryHandle memory, void*& out) const { return call<&OfxImageEffectSuiteV1::imageMemoryLock>("imageMemoryLock", memory, &out); }
	Error unlockMemory(OfxImageMemoryHandle memory) const { return call<&OfxImageEffectSuiteV1::imageMemoryUnlock>("imageMemoryUnlock", memory); }
};

/*! `OfxParameterSuite` version 1. The value calls take what the C calls take: pointers for a read,
    values for a write, one per dimension. `ParamSet` is the typed form. */
class ParameterApiV1 : public SuiteApi<OfxParameterSuiteV1> {
public:
	explicit ParameterApiV1(const Suites& suites) : SuiteApi(suites.parameter) {}
	Error define(OfxParamSetHandle set, const char* type, const std::string& name, OfxPropertySetHandle& out) const { return call<&OfxParameterSuiteV1::paramDefine>("paramDefine", set, type, name.c_str(), &out); }
	Error parameter(OfxParamSetHandle set, const std::string& name, OfxParamHandle& out, OfxPropertySetHandle* properties = nullptr) const { return call<&OfxParameterSuiteV1::paramGetHandle>("paramGetHandle", set, name.c_str(), &out, properties); }
	Error setPropertySet(OfxParamSetHandle set, OfxPropertySetHandle& out) const { return call<&OfxParameterSuiteV1::paramSetGetPropertySet>("paramSetGetPropertySet", set, &out); }
	Error propertySet(OfxParamHandle parameter, OfxPropertySetHandle& out) const { return call<&OfxParameterSuiteV1::paramGetPropertySet>("paramGetPropertySet", parameter, &out); }
	template <typename... Out>
	Error get(OfxParamHandle parameter, Out*... out) const { return call<&OfxParameterSuiteV1::paramGetValue>("paramGetValue", parameter, out...); }
	template <typename... Out>
	Error getAt(OfxParamHandle parameter, Time time, Out*... out) const { return call<&OfxParameterSuiteV1::paramGetValueAtTime>("paramGetValueAtTime", parameter, time, out...); }
	template <typename... Out>
	Error derivative(OfxParamHandle parameter, Time time, Out*... out) const { return call<&OfxParameterSuiteV1::paramGetDerivative>("paramGetDerivative", parameter, time, out...); }
	template <typename... Out>
	Error integral(OfxParamHandle parameter, Time from, Time to, Out*... out) const { return call<&OfxParameterSuiteV1::paramGetIntegral>("paramGetIntegral", parameter, from, to, out...); }
	template <typename... In>
	Error set(OfxParamHandle parameter, In... values) const { return call<&OfxParameterSuiteV1::paramSetValue>("paramSetValue", parameter, values...); }
	template <typename... In>
	Error setAt(OfxParamHandle parameter, Time time, In... values) const { return call<&OfxParameterSuiteV1::paramSetValueAtTime>("paramSetValueAtTime", parameter, time, values...); }
	Error keyCount(OfxParamHandle parameter, unsigned& out) const { return call<&OfxParameterSuiteV1::paramGetNumKeys>("paramGetNumKeys", parameter, &out); }
	Error keyTime(OfxParamHandle parameter, unsigned index, Time& out) const { return call<&OfxParameterSuiteV1::paramGetKeyTime>("paramGetKeyTime", parameter, index, &out); }
	/*! `direction` is 0 for a key at the time, below 0 for the one before, above 0 for the one after. */
	Error keyIndex(OfxParamHandle parameter, Time time, int direction, int& out) const { return call<&OfxParameterSuiteV1::paramGetKeyIndex>("paramGetKeyIndex", parameter, time, direction, &out); }
	Error deleteKey(OfxParamHandle parameter, Time time) const { return call<&OfxParameterSuiteV1::paramDeleteKey>("paramDeleteKey", parameter, time); }
	Error deleteAllKeys(OfxParamHandle parameter) const { return call<&OfxParameterSuiteV1::paramDeleteAllKeys>("paramDeleteAllKeys", parameter); }
	/*! Does nothing on Resolve and still reports success (Q-RESOLVE-006). */
	Error copy(OfxParamHandle to, OfxParamHandle from, Time offset, const OfxRangeD* range = nullptr) const { return call<&OfxParameterSuiteV1::paramCopy>("paramCopy", to, from, offset, range); }
	Error editBegin(OfxParamSetHandle set, const std::string& name) const { return call<&OfxParameterSuiteV1::paramEditBegin>("paramEditBegin", set, name.c_str()); }
	Error editEnd(OfxParamSetHandle set) const { return call<&OfxParameterSuiteV1::paramEditEnd>("paramEditEnd", set); }
};

/*! `OfxParametricParameterSuite` version 1. Absent on Resolve (Q-RESOLVE-022). */
class ParametricApiV1 : public SuiteApi<OfxParametricParameterSuiteV1> {
public:
	explicit ParametricApiV1(const Suites& suites) : SuiteApi(suites.parametric) {}
	Error value(OfxParamHandle parameter, int curve, Time time, double position, double& out) const { return call<&OfxParametricParameterSuiteV1::parametricParamGetValue>("parametricParamGetValue", parameter, curve, time, position, &out); }
	Error pointCount(OfxParamHandle parameter, int curve, Time time, int& out) const { return call<&OfxParametricParameterSuiteV1::parametricParamGetNControlPoints>("parametricParamGetNControlPoints", parameter, curve, time, &out); }
	Error point(OfxParamHandle parameter, int curve, Time time, int index, Point2D& out) const { return call<&OfxParametricParameterSuiteV1::parametricParamGetNthControlPoint>("parametricParamGetNthControlPoint", parameter, curve, time, index, &out.x, &out.y); }
	Error setPoint(OfxParamHandle parameter, int curve, Time time, int index, Point2D point, bool addKey) const { return call<&OfxParametricParameterSuiteV1::parametricParamSetNthControlPoint>("parametricParamSetNthControlPoint", parameter, curve, time, index, point.x, point.y, addKey); }
	Error addPoint(OfxParamHandle parameter, int curve, Time time, Point2D point, bool addKey) const { return call<&OfxParametricParameterSuiteV1::parametricParamAddControlPoint>("parametricParamAddControlPoint", parameter, curve, time, point.x, point.y, addKey); }
	Error deletePoint(OfxParamHandle parameter, int curve, int index) const { return call<&OfxParametricParameterSuiteV1::parametricParamDeleteControlPoint>("parametricParamDeleteControlPoint", parameter, curve, index); }
	Error deleteAllPoints(OfxParamHandle parameter, int curve) const { return call<&OfxParametricParameterSuiteV1::parametricParamDeleteAllControlPoints>("parametricParamDeleteAllControlPoints", parameter, curve); }
};

/*! `OfxMemorySuite` version 1. */
class MemoryApiV1 : public SuiteApi<OfxMemorySuiteV1> {
public:
	explicit MemoryApiV1(const Suites& suites) : SuiteApi(suites.memory) {}
	Error allocate(void* effect, std::size_t bytes, void*& out) const { return call<&OfxMemorySuiteV1::memoryAlloc>("memoryAlloc", effect, bytes, &out); }
	Error free(void* memory) const { return call<&OfxMemorySuiteV1::memoryFree>("memoryFree", memory); }
};

/*! `OfxMultiThreadSuite` version 1. `HostThreading` picks between it and the plug-in's own
    threads. */
class MultiThreadApiV1 : public SuiteApi<OfxMultiThreadSuiteV1> {
public:
	explicit MultiThreadApiV1(const Suites& suites) : SuiteApi(suites.multiThread) {}
	Error run(OfxThreadFunctionV1* function, unsigned threads, void* argument) const { return call<&OfxMultiThreadSuiteV1::multiThread>("multiThread", function, threads, argument); }
	Error cpuCount(unsigned& out) const { return call<&OfxMultiThreadSuiteV1::multiThreadNumCPUs>("multiThreadNumCPUs", &out); }
	Error index(unsigned& out) const { return call<&OfxMultiThreadSuiteV1::multiThreadIndex>("multiThreadIndex", &out); }
	bool isSpawnedThread() const { return raw() != nullptr && raw()->multiThreadIsSpawnedThread != nullptr && raw()->multiThreadIsSpawnedThread() != 0; }
	Error createMutex(OfxMutexHandle& out, int lockCount = 0) const { return call<&OfxMultiThreadSuiteV1::mutexCreate>("mutexCreate", &out, lockCount); }
	Error destroyMutex(OfxMutexHandle mutex) const { return call<&OfxMultiThreadSuiteV1::mutexDestroy>("mutexDestroy", mutex); }
	Error lockMutex(OfxMutexHandle mutex) const { return call<&OfxMultiThreadSuiteV1::mutexLock>("mutexLock", mutex); }
	Error unlockMutex(OfxMutexHandle mutex) const { return call<&OfxMultiThreadSuiteV1::mutexUnLock>("mutexUnLock", mutex); }
	Error tryLockMutex(OfxMutexHandle mutex) const { return call<&OfxMultiThreadSuiteV1::mutexTryLock>("mutexTryLock", mutex); }
};

/*! `OfxMessageSuite` version 1. */
class MessageApiV1 : public SuiteApi<OfxMessageSuiteV1> {
public:
	explicit MessageApiV1(const Suites& suites) : SuiteApi(suites.messageV1) {}
	/*! The host's status, which answers a question with `kOfxStatReplyYes` or `kOfxStatReplyNo`. */
	OfxStatus message(void* effect, const char* type, const std::string& id, const std::string& text) const;
};

/*! `OfxMessageSuite` version 2. Unavailable when one of its functions is null (Q-RESOLVE-007). */
class MessageApiV2 : public SuiteApi<OfxMessageSuiteV2> {
public:
	explicit MessageApiV2(const Suites& suites) : SuiteApi(suites.messageV2Usable() ? suites.messageV2 : nullptr) {}
	Error setPersistentMessage(void* effect, const char* type, const std::string& id, const std::string& text) const { return call<&OfxMessageSuiteV2::setPersistentMessage>("setPersistentMessage", effect, type, id.c_str(), "%s", text.c_str()); }
	Error clearPersistentMessage(void* effect) const { return call<&OfxMessageSuiteV2::clearPersistentMessage>("clearPersistentMessage", effect); }
};

/*! `OfxProgressSuite` version 1. */
class ProgressApiV1 : public SuiteApi<OfxProgressSuiteV1> {
public:
	explicit ProgressApiV1(const Suites& suites) : SuiteApi(suites.progressV1) {}
	Error start(void* effect, const std::string& label) const { return call<&OfxProgressSuiteV1::progressStart>("progressStart", effect, label.c_str()); }
	Error update(void* effect, double fraction) const { return call<&OfxProgressSuiteV1::progressUpdate>("progressUpdate", effect, fraction); }
	Error end(void* effect) const { return call<&OfxProgressSuiteV1::progressEnd>("progressEnd", effect); }
};

/*! `OfxProgressSuite` version 2, which names the message. */
class ProgressApiV2 : public SuiteApi<OfxProgressSuiteV2> {
public:
	explicit ProgressApiV2(const Suites& suites) : SuiteApi(suites.progressV2) {}
	Error start(void* effect, const std::string& message, const std::string& id) const { return call<&OfxProgressSuiteV2::progressStart>("progressStart", effect, message.c_str(), id.c_str()); }
	Error update(void* effect, double fraction) const { return call<&OfxProgressSuiteV2::progressUpdate>("progressUpdate", effect, fraction); }
	Error end(void* effect) const { return call<&OfxProgressSuiteV2::progressEnd>("progressEnd", effect); }
};

/*! `OfxTimeLineSuite` version 1. */
class TimeLineApiV1 : public SuiteApi<OfxTimeLineSuiteV1> {
public:
	explicit TimeLineApiV1(const Suites& suites) : SuiteApi(suites.timeLine) {}
	Error time(void* effect, Time& out) const { return call<&OfxTimeLineSuiteV1::getTime>("getTime", effect, &out); }
	Error goTo(void* effect, Time time) const { return call<&OfxTimeLineSuiteV1::gotoTime>("gotoTime", effect, time); }
	Error bounds(void* effect, Time& first, Time& last) const { return call<&OfxTimeLineSuiteV1::getTimeBounds>("getTimeBounds", effect, &first, &last); }
};

/*! `OfxImageEffectOpenGLRenderSuite` version 1. */
class OpenGLRenderApiV1 : public SuiteApi<OfxImageEffectOpenGLRenderSuiteV1> {
public:
	explicit OpenGLRenderApiV1(const Suites& suites) : SuiteApi(suites.openGLRender) {}
	Error loadTexture(OfxImageClipHandle clip, Time time, const char* format, const OfxRectD* region, OfxPropertySetHandle& out) const { return call<&OfxImageEffectOpenGLRenderSuiteV1::clipLoadTexture>("clipLoadTexture", clip, time, format, region, &out); }
	Error freeTexture(OfxPropertySetHandle texture) const { return call<&OfxImageEffectOpenGLRenderSuiteV1::clipFreeTexture>("clipFreeTexture", texture); }
	Error flushResources() const { return call<&OfxImageEffectOpenGLRenderSuiteV1::flushResources>("flushResources"); }
};

/*! `OfxDrawSuite` version 1. `DrawSuiteKit` draws an overlay control through it. */
class DrawApiV1 : public SuiteApi<OfxDrawSuiteV1> {
public:
	explicit DrawApiV1(const Suites& suites) : SuiteApi(suites.draw) {}
	Error standardColour(OfxDrawContextHandle context, OfxStandardColour role, OfxRGBAColourF& out) const { return call<&OfxDrawSuiteV1::getColour>("getColour", context, role, &out); }
	Error setColour(OfxDrawContextHandle context, const OfxRGBAColourF& colour) const { return call<&OfxDrawSuiteV1::setColour>("setColour", context, &colour); }
	Error setLineWidth(OfxDrawContextHandle context, float width) const { return call<&OfxDrawSuiteV1::setLineWidth>("setLineWidth", context, width); }
	Error setLineStipple(OfxDrawContextHandle context, OfxDrawLineStipplePattern pattern) const { return call<&OfxDrawSuiteV1::setLineStipple>("setLineStipple", context, pattern); }
	Error draw(OfxDrawContextHandle context, OfxDrawPrimitive primitive, const std::vector<OfxPointD>& points) const { return call<&OfxDrawSuiteV1::draw>("draw", context, primitive, points.data(), static_cast<int>(points.size())); }
	Error drawText(OfxDrawContextHandle context, const std::string& text, const OfxPointD& position, int alignment) const { return call<&OfxDrawSuiteV1::drawText>("drawText", context, text.c_str(), &position, alignment); }
};

/*! `OfxInteractSuite` version 1. */
class InteractApiV1 : public SuiteApi<OfxInteractSuiteV1> {
public:
	explicit InteractApiV1(const Suites& suites) : SuiteApi(suites.interact) {}
	Error swapBuffers(OfxInteractHandle interact) const { return call<&OfxInteractSuiteV1::interactSwapBuffers>("interactSwapBuffers", interact); }
	Error redraw(OfxInteractHandle interact) const { return call<&OfxInteractSuiteV1::interactRedraw>("interactRedraw", interact); }
	Error propertySet(OfxInteractHandle interact, OfxPropertySetHandle& out) const { return call<&OfxInteractSuiteV1::interactGetPropertySet>("interactGetPropertySet", interact, &out); }
};

/*! `OfxDialogSuite` version 1. `requestDialog` runs a function through it. */
class DialogApiV1 : public SuiteApi<OfxDialogSuiteV1> {
public:
	explicit DialogApiV1(const Suites& suites) : SuiteApi(suites.dialog) {}
	Error request(void* userData) const { return call<&OfxDialogSuiteV1::RequestDialog>("RequestDialog", userData); }
	Error notifyRedrawPending() const { return call<&OfxDialogSuiteV1::NotifyRedrawPending>("NotifyRedrawPending"); }
};

OFXGRIP_NAMESPACE_END
