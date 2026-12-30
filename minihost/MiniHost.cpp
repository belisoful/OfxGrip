// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/minihost/CudaDevice.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>

#include <ofxgrip/ofx/api/NatronExtensions.hpp>
#include <ofxgrip/ofx/api/NukeExtensions.hpp>

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#endif

#include "ofx-native-v1.5_aces-v1.3_ocio-v2.3.h"
#include "ofxColour.h"
#include "ofxDialog.h"
#include "ofxDrawSuite.h"
#include "ofxGPURender.h"
#include "ofxInteract.h"
#include "ofxKeySyms.h"
#include "ofxMemory.h"
#include "ofxMessage.h"
#include "ofxMultiThread.h"
#include "ofxParametricParam.h"
#include "ofxProgress.h"
#include "ofxTimeLine.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <sstream>
#include <thread>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN
namespace minihost {

// ---- objects ------------------------------------------------------------------------------------

/*! An image handed to the plug-in. The property set references pixels someone else owns. */
struct Image {
	PropSet props;
	std::shared_ptr<const ImageBuffer> keepAlive;
};

/*! A clip, descriptor or instance. */
class Clip {
public:
	explicit Clip(std::string name) : name_(std::move(name))
	{
		props_.setString(kOfxPropType, kOfxTypeClip);
		props_.setString(kOfxPropName, name_);
	}
	/*! The region the clip states while it has no image. */
	std::optional<RectD> emptyRegion;
	const std::string& name() const noexcept { return name_; }
	PropSet& props() noexcept { return props_; }
	std::shared_ptr<const ImageBuffer> image() const
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return image_;
	}
	void setImage(std::shared_ptr<const ImageBuffer> image)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		image_ = std::move(image);
	}
	/*! The image at a frame: the one given for that frame, else the clip's image. The flag
	    says whether it is a frame's own image. */
	std::shared_ptr<const ImageBuffer> imageAt(Time time, bool& timed) const
	{
		std::function<std::shared_ptr<const ImageBuffer>(Time)> source;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			const auto it = timed_.find(time);
			timed = it != timed_.end() || source_;
			if (it != timed_.end()) {
				return it->second;
			}
			if (!source_) {
				return image_;
			}
			source = source_;
		}
		return source(time);
	}
	void setSource(std::function<std::shared_ptr<const ImageBuffer>(Time)> source)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		source_ = std::move(source);
	}
	/*! The clip's image and each frame's own image. */
	std::vector<std::shared_ptr<const ImageBuffer>> images() const
	{
		std::lock_guard<std::mutex> lock(mutex_);
		std::vector<std::shared_ptr<const ImageBuffer>> out;
		if (image_) {
			out.push_back(image_);
		}
		for (const auto& [time, image] : timed_) {
			if (image) {
				out.push_back(image);
			}
		}
		return out;
	}
	void setImageAt(Time time, std::shared_ptr<const ImageBuffer> image)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		timed_[time] = std::move(image);
	}
	/*! The color of the first view is the clip's image. */
	std::shared_ptr<const ImageBuffer> plane(const std::string& name, int view) const
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const auto it = planes_.find({name, view});
		return it != planes_.end() ? it->second : name == nuke::kPlaneColour && view == 0 ? image_ : nullptr;
	}
	void setPlane(const std::string& name, int view, std::shared_ptr<const ImageBuffer> image)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		planes_[{name, view}] = std::move(image);
	}
	bool isOutput() const noexcept { return name_ == kOfxImageEffectOutputClipName; }

	OfxImageClipHandle handle() noexcept { return reinterpret_cast<OfxImageClipHandle>(this); }
	static Clip* from(OfxImageClipHandle h) noexcept { return reinterpret_cast<Clip*>(h); }

private:
	std::string name_;
	PropSet props_;
	mutable std::mutex mutex_;
	std::shared_ptr<const ImageBuffer> image_;
	std::map<Time, std::shared_ptr<const ImageBuffer>> timed_;
	std::function<std::shared_ptr<const ImageBuffer>(Time)> source_;
	std::map<std::pair<std::string, int>, std::shared_ptr<const ImageBuffer>> planes_;
};

/*! A camera input. The instance's is connected while it has parameters. */
struct CameraObject {
	std::string name;
	PropSet props;
	std::map<std::string, std::vector<double>> parameters;
};

/*! An effect descriptor or instance. */
class EffectObject {
public:
	EffectObject(MiniHost& host, bool isInstance) : host_(host), instance_(isInstance), params_(std::make_unique<ParamSet>()) {}
	PropSet& props() noexcept { return props_; }
	ParamSet& params() noexcept { return *params_; }
	void setParams(std::unique_ptr<ParamSet> p) { params_ = std::move(p); }
	Clip* defineClip(const std::string& name)
	{
		if (Clip* existing = clip(name)) {
			return existing;
		}
		clips_.push_back(std::make_unique<Clip>(name));
		return clips_.back().get();
	}
	Clip* clip(const std::string& name) const noexcept
	{
		for (const auto& c : clips_) {
			if (c->name() == name) {
				return c.get();
			}
		}
		return nullptr;
	}
	const std::vector<std::unique_ptr<Clip>>& clips() const noexcept { return clips_; }
	std::map<std::string, CameraObject> cameras;
	bool isInstance() const noexcept { return instance_; }
	MiniHost& host() noexcept { return host_; }
	Instance* instance{nullptr};

	OfxImageEffectHandle handle() noexcept { return reinterpret_cast<OfxImageEffectHandle>(this); }
	static EffectObject* from(OfxImageEffectHandle h) noexcept { return reinterpret_cast<EffectObject*>(h); }
	static EffectObject* from(const void* h) noexcept { return reinterpret_cast<EffectObject*>(const_cast<void*>(h)); }

private:
	MiniHost& host_;
	bool instance_;
	PropSet props_;
	std::unique_ptr<ParamSet> params_;
	std::vector<std::unique_ptr<Clip>> clips_;
};

/*! An overlay interact descriptor or instance. The property set is the first member, so the
    handle the plug-in sees is the object. */
class InteractObject {
public:
	explicit InteractObject(Instance* owner) : instance(owner) {}
	PropSet props;
	Instance* instance;
	OfxInteractHandle handle() noexcept { return reinterpret_cast<OfxInteractHandle>(this); }
	static InteractObject* from(const void* h) noexcept { return reinterpret_cast<InteractObject*>(const_cast<void*>(h)); }
};

namespace {

/*! The draw calls the current draw action records into; the draw context handle is the vector. */
thread_local std::vector<DrawCall>* currentDrawCalls = nullptr;

/*! The actions the current thread is inside. */
thread_local int actionDepth = 0;
/*! The instance whose `syncPrivateData` this thread delivers, but not inside a request for another. */
thread_local const Instance* syncingInstance = nullptr;

struct ActionScope {
	ActionScope() { ++actionDepth; }
	~ActionScope() { --actionDepth; }
	ActionScope(const ActionScope&) = delete;
	ActionScope& operator=(const ActionScope&) = delete;
};

/*! The render task the current thread is inside. The output clip's image comes from here. */
struct RenderTask {
	Instance* instance{nullptr};
	ImageBuffer* output{nullptr};
	RectI tile;
	Point2D renderScale{1, 1};
	Field field{Field::None};
	GpuApi gpu{GpuApi::None};
	void* gpuOutput{nullptr};                             /*!< The output frame's `MTLBuffer`, `cl_mem`, or CUDA memory. */
	const std::map<const ImageBuffer*, void*>* gpuInputs{nullptr}; /*!< Input image → its `MTLBuffer`, `cl_mem`, or CUDA memory. */
	std::map<std::string, ImageBuffer>* planes{nullptr};    /*!< The output planes other than the color. */
	int view{0};
};
thread_local RenderTask* currentTask = nullptr;
thread_local unsigned currentThreadIndex = 0;
thread_local bool spawnedThread = false;

std::mutex& hostTableMutex()
{
	static std::mutex m;
	return m;
}

std::map<const PropSet*, MiniHost*>& hostTable()
{
	static std::map<const PropSet*, MiniHost*> table;
	return table;
}

MiniHost* hostFor(OfxPropertySetHandle hostProps)
{
	std::lock_guard<std::mutex> lock(hostTableMutex());
	auto it = hostTable().find(PropSet::from(hostProps));
	return it == hostTable().end() ? nullptr : it->second;
}

const char* depthName(BitDepth depth)
{
	switch (depth) {
	case BitDepth::UInt8: return kOfxBitDepthByte;
	case BitDepth::UInt16: return kOfxBitDepthShort;
	case BitDepth::Half: return kOfxBitDepthHalf;
	case BitDepth::Float: return kOfxBitDepthFloat;
	case BitDepth::None: break;
	}
	return kOfxBitDepthNone;
}

const char* componentsName(Components c)
{
	switch (c) {
	case Components::RGBA: return kOfxImageComponentRGBA;
	case Components::RGB: return kOfxImageComponentRGB;
	case Components::Alpha: return kOfxImageComponentAlpha;
	case Components::XY: return nuke::kComponentMotionVectors;
	case Components::None: break;
	}
	return kOfxImageComponentNone;
}

const char* premultName(Premultiplication p)
{
	switch (p) {
	case Premultiplication::Opaque: return kOfxImageOpaque;
	case Premultiplication::Premultiplied: return kOfxImagePreMultiplied;
	case Premultiplication::Unpremultiplied: return kOfxImageUnPreMultiplied;
	}
	return kOfxImageOpaque;
}

const char* fieldName(Field f)
{
	switch (f) {
	case Field::None: return kOfxImageFieldNone;
	case Field::Both: return kOfxImageFieldBoth;
	case Field::Lower: return kOfxImageFieldLower;
	case Field::Upper: return kOfxImageFieldUpper;
	case Field::Single: return kOfxImageFieldSingle;
	case Field::Doubled: return kOfxImageFieldDoubled;
	}
	return kOfxImageFieldNone;
}

Image* makeImage(const ImageView& view, std::shared_ptr<const ImageBuffer> keepAlive, Point2D renderScale, bool scaleAlwaysOne, Field field)
{
	auto* image = new Image();
	image->keepAlive = std::move(keepAlive);
	PropSet& p = image->props;
	p.setString(kOfxPropType, kOfxTypeImage);
	p.setString(kOfxImageEffectPropPixelDepth, depthName(view.desc.depth));
	p.setString(kOfxImageEffectPropComponents, componentsName(view.desc.components));
	p.setString(kOfxImageEffectPropPreMultiplication, premultName(view.desc.premultiplication));
	p.setDoubles(kOfxImageEffectPropRenderScale, scaleAlwaysOne ? std::vector<double>{1.0, 1.0} : std::vector<double>{renderScale.x, renderScale.y});
	p.setDouble(kOfxImagePropPixelAspectRatio, view.desc.pixelAspect);
	p.setPointer(kOfxImagePropData, view.data);
	p.setInts(kOfxImagePropBounds, {view.desc.bounds.x1, view.desc.bounds.y1, view.desc.bounds.x2, view.desc.bounds.y2});
	p.setInts(kOfxImagePropRegionOfDefinition, {view.desc.regionOfDefinition.x1, view.desc.regionOfDefinition.y1, view.desc.regionOfDefinition.x2, view.desc.regionOfDefinition.y2});
	p.setInt(kOfxImagePropRowBytes, static_cast<int>(view.rowBytes));
	p.setString(kOfxImagePropField, fieldName(field));
	p.setString(kOfxImagePropUniqueIdentifier, "minihost-image");
	return image;
}

struct MemoryBlock {
	void* data{nullptr};
	int locks{0};
};

struct Mutex {
	std::recursive_mutex mutex;
};

}  // namespace

// ---- suites -------------------------------------------------------------------------------------

struct HostSuites {
	// image effect suite
	static OfxStatus getPropertySet(OfxImageEffectHandle effect, OfxPropertySetHandle* props)
	{
		if (effect == nullptr) {
			return kOfxStatErrBadHandle;
		}
		*props = EffectObject::from(effect)->props().handle();
		return kOfxStatOK;
	}
	static OfxStatus getParamSet(OfxImageEffectHandle effect, OfxParamSetHandle* set)
	{
		if (effect == nullptr) {
			return kOfxStatErrBadHandle;
		}
		*set = EffectObject::from(effect)->params().handle();
		return kOfxStatOK;
	}
	static OfxStatus clipDefine(OfxImageEffectHandle effect, const char* name, OfxPropertySetHandle* props)
	{
		if (effect == nullptr || name == nullptr) {
			return kOfxStatErrBadHandle;
		}
		Clip* clip = EffectObject::from(effect)->defineClip(name);
		if (props != nullptr) {
			*props = clip->props().handle();
		}
		return kOfxStatOK;
	}
	static OfxStatus clipGetHandle(OfxImageEffectHandle effect, const char* name, OfxImageClipHandle* clip, OfxPropertySetHandle* props)
	{
		if (effect == nullptr || name == nullptr) {
			return kOfxStatErrBadHandle;
		}
		Clip* c = EffectObject::from(effect)->clip(name);
		if (c == nullptr) {
			return kOfxStatErrUnknown;
		}
		*clip = c->handle();
		if (props != nullptr) {
			*props = c->props().handle();
		}
		return kOfxStatOK;
	}
	static OfxStatus clipGetPropertySet(OfxImageClipHandle clip, OfxPropertySetHandle* props)
	{
		if (clip == nullptr) {
			return kOfxStatErrBadHandle;
		}
		*props = Clip::from(clip)->props().handle();
		return kOfxStatOK;
	}
	static OfxStatus clipGetImage(OfxImageClipHandle clipHandle, OfxTime time, const OfxRectD*, OfxPropertySetHandle* imageHandle)
	{
		if (clipHandle == nullptr || imageHandle == nullptr) {
			return kOfxStatErrBadHandle;
		}
		Clip* clip = Clip::from(clipHandle);
		RenderTask* task = currentTask;
		const Point2D scale = task != nullptr ? task->renderScale : Point2D{1, 1};
		const Field field = task != nullptr ? task->field : Field::None;
		if (clip->isOutput()) {
			if (task == nullptr || task->output == nullptr) {
				*imageHandle = nullptr;
				return kOfxStatFailed;
			}
			ImageView full = task->output->view();
			const bool scaleOne = task->instance->host().options().imageScaleAlwaysOne;
			if (task->gpu != GpuApi::None) {
				// A GPU frame covers the whole window; the render window selects the tile.
				full.data = static_cast<std::uint8_t*>(task->gpuOutput);
				*imageHandle = makeImage(full, nullptr, scale, scaleOne, field)->props.handle();
				return kOfxStatOK;
			}
			ImageView tile = full.subView(task->tile);
			tile.desc.regionOfDefinition = full.desc.regionOfDefinition;
			Image* image = makeImage(tile, nullptr, scale, scaleOne, field);
			const std::string& context = task->instance->context();
			if (task->instance->host().options().generatorOutputWithoutComponents && context == kOfxImageEffectContextGenerator && task->instance->host().contextClips(context).size() == 1) {
				image->props.setString(kOfxImageEffectPropComponents, kOfxImageComponentNone);
			}
			*imageHandle = image->props.handle();
			return kOfxStatOK;
		}
		bool timed = false;
		std::shared_ptr<const ImageBuffer> image = clip->imageAt(time, timed);
		if (!image) {
			*imageHandle = nullptr;
			return kOfxStatFailed;
		}
		bool scaleOne = false;
		if (task != nullptr) {
			scaleOne = task->instance->host().options().imageScaleAlwaysOne;
		}
		ImageView view = image->view();
		if (task != nullptr && task->gpu != GpuApi::None && task->gpuInputs != nullptr) {
			auto gpu = task->gpuInputs->find(image.get());
			if (gpu != task->gpuInputs->end()) {
				view.data = static_cast<std::uint8_t*>(gpu->second);
			}
		}
		*imageHandle = makeImage(view, image, scale, scaleOne, field)->props.handle();
		return kOfxStatOK;
	}
	/*! The one image of a plane and a view. The host renders planes on the CPU. */
	static OfxStatus clipGetImagePlaneV2(OfxImageClipHandle clipHandle, OfxTime time, int view, const char* plane, const OfxRectD* region, OfxPropertySetHandle* imageHandle)
	{
		if (clipHandle == nullptr || imageHandle == nullptr || plane == nullptr) {
			return kOfxStatErrBadHandle;
		}
		Clip* clip = Clip::from(clipHandle);
		RenderTask* task = currentTask;
		const std::string name = plane;
		*imageHandle = nullptr;
		if (name == nuke::kPlaneColour && (clip->isOutput() || view == 0)) {
			return clipGetImage(clipHandle, time, region, imageHandle);
		}
		const Point2D scale = task != nullptr ? task->renderScale : Point2D{1, 1};
		const Field field = task != nullptr ? task->field : Field::None;
		if (clip->isOutput()) {
			if (task == nullptr || task->planes == nullptr || task->planes->find(name) == task->planes->end()) {
				return kOfxStatFailed;
			}
			const ImageView full = task->planes->at(name).view();
			ImageView tile = full.subView(task->tile);
			tile.desc.regionOfDefinition = full.desc.regionOfDefinition;
			*imageHandle = makeImage(tile, nullptr, scale, false, field)->props.handle();
			return kOfxStatOK;
		}
		const std::shared_ptr<const ImageBuffer> image = clip->plane(name, view);
		if (!image) {
			return kOfxStatFailed;
		}
		*imageHandle = makeImage(image->view(), image, scale, false, field)->props.handle();
		return kOfxStatOK;
	}
	static OfxStatus clipGetImagePlaneV1(OfxImageClipHandle clip, OfxTime time, const char* plane, const OfxRectD* region, OfxPropertySetHandle* imageHandle)
	{
		return clipGetImagePlaneV2(clip, time, currentTask != nullptr ? currentTask->view : 0, plane, region, imageHandle);
	}
	static OfxStatus clipGetViewRegion(OfxImageClipHandle clipHandle, OfxTime time, int view, OfxRectD* bounds)
	{
		if (clipHandle == nullptr || bounds == nullptr) {
			return kOfxStatErrBadHandle;
		}
		if (view == 0) {
			return clipGetRegionOfDefinition(clipHandle, time, bounds);
		}
		const std::shared_ptr<const ImageBuffer> image = Clip::from(clipHandle)->plane(nuke::kPlaneColour, view);
		if (!image) {
			return kOfxStatFailed;
		}
		const RectD b = toCanonical(image->desc().bounds, image->desc().renderScale, image->desc().pixelAspect);
		*bounds = {b.x1, b.y1, b.x2, b.y2};
		return kOfxStatOK;
	}
	static OfxStatus getViewName(OfxImageEffectHandle effect, int view, const char** name)
	{
		const std::vector<std::string>& views = EffectObject::from(effect)->host().options().views;
		if (view < 0 || static_cast<std::size_t>(view) >= views.size()) {
			return kOfxStatErrBadIndex;
		}
		*name = views[static_cast<std::size_t>(view)].c_str();
		return kOfxStatOK;
	}
	static OfxStatus getViewCount(OfxImageEffectHandle effect, int* count)
	{
		*count = static_cast<int>(EffectObject::from(effect)->host().options().views.size());
		return kOfxStatOK;
	}

	// camera suite
	static OfxStatus cameraDefine(OfxImageEffectHandle effect, const char* name, OfxPropertySetHandle* props)
	{
		CameraObject& camera = EffectObject::from(effect)->cameras[name];
		camera.name = name;
		camera.props.setString(kOfxPropType, "NukeCamera");
		camera.props.setString(kOfxPropName, name);
		if (props != nullptr) {
			*props = camera.props.handle();
		}
		return kOfxStatOK;
	}
	static OfxStatus cameraGetHandle(OfxImageEffectHandle effect, const char* name, nuke::CameraHandle* camera, OfxPropertySetHandle* props)
	{
		auto& cameras = EffectObject::from(effect)->cameras;
		const auto it = cameras.find(name);
		if (it == cameras.end()) {
			return kOfxStatErrUnknown;
		}
		*camera = reinterpret_cast<nuke::CameraHandle>(&it->second);
		if (props != nullptr) {
			*props = it->second.props.handle();
		}
		return kOfxStatOK;
	}
	static OfxStatus cameraGetPropertySet(nuke::CameraHandle camera, OfxPropertySetHandle* props)
	{
		*props = reinterpret_cast<CameraObject*>(camera)->props.handle();
		return kOfxStatOK;
	}
	static OfxStatus cameraGetParameter(nuke::CameraHandle handle, const char* name, double, int, double* values, int count)
	{
		const CameraObject& camera = *reinterpret_cast<CameraObject*>(handle);
		if (camera.parameters.empty()) {
			return kOfxStatFailed;
		}
		const auto it = camera.parameters.find(name);
		if (it == camera.parameters.end() || it->second.size() != static_cast<std::size_t>(count)) {
			return kOfxStatErrUnknown;
		}
		std::copy(it->second.begin(), it->second.end(), values);
		return kOfxStatOK;
	}

	static OfxStatus clipReleaseImage(OfxPropertySetHandle imageHandle)
	{
		if (imageHandle == nullptr) {
			return kOfxStatErrBadHandle;
		}
		// The property set is the first member of Image, so the handle is the Image.
		delete reinterpret_cast<Image*>(PropSet::from(imageHandle));
		return kOfxStatOK;
	}
	static OfxStatus clipGetRegionOfDefinition(OfxImageClipHandle clipHandle, OfxTime, OfxRectD* bounds)
	{
		if (clipHandle == nullptr || bounds == nullptr) {
			return kOfxStatErrBadHandle;
		}
		Clip* clip = Clip::from(clipHandle);
		std::shared_ptr<const ImageBuffer> image = clip->image();
		if (!image) {
			if (!clip->emptyRegion) {
				return kOfxStatFailed;
			}
			const RectD& stated = *clip->emptyRegion;
			*bounds = {stated.x1, stated.y1, stated.x2, stated.y2};
			return kOfxStatOK;
		}
		const RectD b = toCanonical(image->desc().bounds, image->desc().renderScale, image->desc().pixelAspect);
		*bounds = {b.x1, b.y1, b.x2, b.y2};
		return kOfxStatOK;
	}
	static int abort(OfxImageEffectHandle effect)
	{
		if (effect == nullptr) {
			return 0;
		}
		Instance* instance = EffectObject::from(effect)->instance;
		return instance != nullptr && instance->abortFlag.load() ? 1 : 0;
	}
	static OfxStatus imageMemoryAlloc(OfxImageEffectHandle, size_t nBytes, OfxImageMemoryHandle* memoryHandle)
	{
		auto* block = new MemoryBlock();
		block->data = std::malloc(nBytes == 0 ? 1 : nBytes);
		*memoryHandle = reinterpret_cast<OfxImageMemoryHandle>(block);
		return kOfxStatOK;
	}
	static OfxStatus imageMemoryFree(OfxImageMemoryHandle memoryHandle)
	{
		auto* block = reinterpret_cast<MemoryBlock*>(memoryHandle);
		if (block == nullptr) {
			return kOfxStatErrBadHandle;
		}
		std::free(block->data);
		delete block;
		return kOfxStatOK;
	}
	static OfxStatus imageMemoryLock(OfxImageMemoryHandle memoryHandle, void** returnedPtr)
	{
		auto* block = reinterpret_cast<MemoryBlock*>(memoryHandle);
		if (block == nullptr) {
			return kOfxStatErrBadHandle;
		}
		block->locks++;
		*returnedPtr = block->data;
		return kOfxStatOK;
	}
	static OfxStatus imageMemoryUnlock(OfxImageMemoryHandle memoryHandle)
	{
		auto* block = reinterpret_cast<MemoryBlock*>(memoryHandle);
		if (block == nullptr) {
			return kOfxStatErrBadHandle;
		}
		if (block->locks > 0) {
			block->locks--;
		}
		return kOfxStatOK;
	}

	// memory suite
	static OfxStatus memoryAlloc(void*, size_t nBytes, void** allocatedData)
	{
		*allocatedData = std::malloc(nBytes == 0 ? 1 : nBytes);
		return *allocatedData != nullptr ? kOfxStatOK : kOfxStatErrMemory;
	}
	static OfxStatus memoryFree(void* allocatedData)
	{
		std::free(allocatedData);
		return kOfxStatOK;
	}

	// multithread suite
	static OfxStatus multiThread(OfxThreadFunctionV1 func, unsigned int nThreads, void* customArg)
	{
		if (func == nullptr) {
			return kOfxStatErrValue;
		}
		if (nThreads <= 1) {
			func(0, 1, customArg);
			return kOfxStatOK;
		}
		std::vector<std::thread> threads;
		threads.reserve(nThreads);
		for (unsigned i = 0; i < nThreads; ++i) {
			threads.emplace_back([=]() {
				currentThreadIndex = i;
				spawnedThread = true;
				func(i, nThreads, customArg);
				spawnedThread = false;
			});
		}
		for (std::thread& t : threads) {
			t.join();
		}
		return kOfxStatOK;
	}
	static OfxStatus multiThreadDummy(OfxThreadFunctionV1 func, unsigned int, void* customArg)
	{
		// Q-RESOLVE-003: the stub runs the function once, as if there were one thread.
		if (func == nullptr) {
			return kOfxStatErrValue;
		}
		func(0, 1, customArg);
		return kOfxStatOK;
	}
	static OfxStatus multiThreadNumCPUs(unsigned int* nCPUs)
	{
		const unsigned hw = std::thread::hardware_concurrency();
		*nCPUs = hw == 0 ? 1 : hw;
		return kOfxStatOK;
	}
	static OfxStatus multiThreadIndex(unsigned int* threadIndex)
	{
		*threadIndex = currentThreadIndex;
		return kOfxStatOK;
	}
	static int multiThreadIsSpawnedThread() { return spawnedThread ? 1 : 0; }
	static OfxStatus mutexCreate(OfxMutexHandle* mutex, int lockCount)
	{
		auto* m = new Mutex();
		for (int i = 0; i < lockCount; ++i) {
			m->mutex.lock();
		}
		*mutex = reinterpret_cast<OfxMutexHandle>(m);
		return kOfxStatOK;
	}
	static OfxStatus mutexDestroy(const OfxMutexHandle mutex)
	{
		delete reinterpret_cast<Mutex*>(mutex);
		return kOfxStatOK;
	}
	static OfxStatus mutexLock(const OfxMutexHandle mutex)
	{
		reinterpret_cast<Mutex*>(mutex)->mutex.lock();
		return kOfxStatOK;
	}
	static OfxStatus mutexUnLock(const OfxMutexHandle mutex)
	{
		reinterpret_cast<Mutex*>(mutex)->mutex.unlock();
		return kOfxStatOK;
	}
	static OfxStatus mutexTryLock(const OfxMutexHandle mutex)
	{
		return reinterpret_cast<Mutex*>(mutex)->mutex.try_lock() ? kOfxStatOK : kOfxStatFailed;
	}

	// message suites
	static Instance* instanceOf(void* handle)
	{
		if (handle == nullptr) {
			return nullptr;
		}
		EffectObject* object = EffectObject::from(handle);
		return object->isInstance() ? object->instance : nullptr;
	}
	static OfxStatus message(void* handle, const char* messageType, const char* messageId, const char* format, ...)
	{
		char buffer[4096];
		va_list args;
		va_start(args, format);
		std::vsnprintf(buffer, sizeof buffer, format ? format : "", args);
		va_end(args);
		std::string line = std::string(messageType ? messageType : "?") + "|" + (messageId ? messageId : "") + "|" + buffer;
		if (Instance* instance = instanceOf(handle)) {
			std::lock_guard<std::mutex> lock(instance->mutex_);
			instance->messages_.push_back(std::move(line));
		}
		if (messageType != nullptr && std::strcmp(messageType, kOfxMessageQuestion) == 0) {
			return kOfxStatReplyYes;
		}
		return kOfxStatOK;
	}
	static OfxStatus setPersistentMessage(void* handle, const char* messageType, const char* messageId, const char* format, ...)
	{
		char buffer[4096];
		va_list args;
		va_start(args, format);
		std::vsnprintf(buffer, sizeof buffer, format ? format : "", args);
		va_end(args);
		if (Instance* instance = instanceOf(handle)) {
			std::lock_guard<std::mutex> lock(instance->mutex_);
			instance->persistentMessage_ = std::string(messageType ? messageType : "?") + "|" + (messageId ? messageId : "") + "|" + buffer;
			return kOfxStatOK;
		}
		return kOfxStatErrBadHandle;
	}
	static OfxStatus clearPersistentMessage(void* handle)
	{
		if (Instance* instance = instanceOf(handle)) {
			std::lock_guard<std::mutex> lock(instance->mutex_);
			instance->persistentMessage_.clear();
			return kOfxStatOK;
		}
		return kOfxStatErrBadHandle;
	}

	// progress suites
	static OfxStatus progressStartV1(void* handle, const char*)
	{
		if (Instance* instance = instanceOf(handle)) {
			std::lock_guard<std::mutex> lock(instance->mutex_);
			instance->progress_.push_back(0.0);
		}
		return kOfxStatOK;
	}
	static OfxStatus progressStartV2(void* handle, const char*, const char*) { return progressStartV1(handle, nullptr); }
	static OfxStatus progressUpdate(void* handle, double progress)
	{
		if (Instance* instance = instanceOf(handle)) {
			std::lock_guard<std::mutex> lock(instance->mutex_);
			instance->progress_.push_back(progress);
			return instance->progressCancelled ? kOfxStatReplyNo : kOfxStatOK;
		}
		return kOfxStatOK;
	}
	static OfxStatus progressEnd(void* handle)
	{
		if (Instance* instance = instanceOf(handle)) {
			std::lock_guard<std::mutex> lock(instance->mutex_);
			instance->progress_.push_back(1.0);
		}
		return kOfxStatOK;
	}

	// timeline suite
	static OfxStatus getTime(void* handle, double* time)
	{
		if (Instance* instance = instanceOf(handle)) {
			if (instance->host().options().timeLineRefuses) {
				return kOfxStatErrUnsupported;
			}
			*time = instance->currentTime();
			return kOfxStatOK;
		}
		return kOfxStatErrBadHandle;
	}
	static OfxStatus gotoTime(void* handle, double time)
	{
		if (Instance* instance = instanceOf(handle)) {
			if (instance->host().options().timeLineRefuses) {
				return kOfxStatErrUnsupported;
			}
			instance->setCurrentTime(time);
			return kOfxStatOK;
		}
		return kOfxStatErrBadHandle;
	}
	static OfxStatus getTimeBounds(void* handle, double* first, double* last)
	{
		if (Instance* instance = instanceOf(handle)) {
			*first = instance->project().firstFrame;
			*last = instance->project().lastFrame;
			return kOfxStatOK;
		}
		return kOfxStatErrBadHandle;
	}

	// interact suite
	static OfxStatus interactSwapBuffers(OfxInteractHandle) { return kOfxStatOK; }
	static OfxStatus interactRedraw(OfxInteractHandle handle)
	{
		if (handle == nullptr) {
			return kOfxStatErrBadHandle;
		}
		InteractObject* object = InteractObject::from(handle);
		if (object->instance != nullptr) {
			object->instance->redrawRequests_++;
		}
		return kOfxStatOK;
	}
	static OfxStatus interactGetPropertySet(OfxInteractHandle handle, OfxPropertySetHandle* props)
	{
		if (handle == nullptr || props == nullptr) {
			return kOfxStatErrBadHandle;
		}
		*props = InteractObject::from(handle)->props.handle();
		return kOfxStatOK;
	}

	// draw suite: every call lands in the recorder of the draw action in progress
	static std::vector<DrawCall>* drawTarget(OfxDrawContextHandle context)
	{
		auto* target = reinterpret_cast<std::vector<DrawCall>*>(context);
		return target != nullptr && target == currentDrawCalls ? target : nullptr;
	}
	static OfxStatus drawGetColour(OfxDrawContextHandle context, OfxStandardColour colour, OfxRGBAColourF* out)
	{
		if (drawTarget(context) == nullptr || out == nullptr) {
			return kOfxStatFailed;
		}
		if (colour < kOfxStandardColourOverlayBackground || colour > kOfxStandardColourOverlayText) {
			return kOfxStatErrValue;
		}
		const float level = colour == kOfxStandardColourOverlayBackground ? 0.0f : 1.0f;
		*out = OfxRGBAColourF{level, level, colour == kOfxStandardColourOverlayText ? 0.5f : level, 1.0f};
		return kOfxStatOK;
	}
	static OfxStatus drawSetColour(OfxDrawContextHandle context, const OfxRGBAColourF* colour)
	{
		std::vector<DrawCall>* target = drawTarget(context);
		if (target == nullptr || colour == nullptr) {
			return kOfxStatFailed;
		}
		DrawCall call;
		call.op = "colour";
		call.colour[0] = colour->r;
		call.colour[1] = colour->g;
		call.colour[2] = colour->b;
		call.colour[3] = colour->a;
		target->push_back(std::move(call));
		return kOfxStatOK;
	}
	static OfxStatus drawSetLineWidth(OfxDrawContextHandle context, float width)
	{
		std::vector<DrawCall>* target = drawTarget(context);
		if (target == nullptr) {
			return kOfxStatFailed;
		}
		DrawCall call;
		call.op = "width";
		call.width = width;
		target->push_back(std::move(call));
		return kOfxStatOK;
	}
	static OfxStatus drawSetLineStipple(OfxDrawContextHandle context, OfxDrawLineStipplePattern pattern)
	{
		std::vector<DrawCall>* target = drawTarget(context);
		if (target == nullptr) {
			return kOfxStatFailed;
		}
		if (pattern < kOfxDrawLineStipplePatternSolid || pattern > kOfxDrawLineStipplePatternDotDash) {
			return kOfxStatErrValue;
		}
		DrawCall call;
		call.op = "stipple";
		call.stipple = static_cast<int>(pattern);
		target->push_back(std::move(call));
		return kOfxStatOK;
	}
	static OfxStatus drawDraw(OfxDrawContextHandle context, OfxDrawPrimitive primitive, const OfxPointD* points, int count)
	{
		std::vector<DrawCall>* target = drawTarget(context);
		if (target == nullptr) {
			return kOfxStatFailed;
		}
		if (points == nullptr || count <= 0) {
			return kOfxStatErrValue;
		}
		DrawCall call;
		switch (primitive) {
		case kOfxDrawPrimitiveLines: call.op = "lines"; break;
		case kOfxDrawPrimitiveLineStrip: call.op = "strip"; break;
		case kOfxDrawPrimitiveLineLoop: call.op = "loop"; break;
		case kOfxDrawPrimitiveRectangle: call.op = "rect"; break;
		case kOfxDrawPrimitivePolygon: call.op = "polygon"; break;
		case kOfxDrawPrimitiveEllipse: call.op = "ellipse"; break;
		default: return kOfxStatErrValue;
		}
		if ((primitive == kOfxDrawPrimitiveRectangle || primitive == kOfxDrawPrimitiveEllipse) && count != 2) {
			return kOfxStatErrValue;
		}
		for (int i = 0; i < count; ++i) {
			call.points.push_back({points[i].x, points[i].y});
		}
		target->push_back(std::move(call));
		return kOfxStatOK;
	}
	static OfxStatus drawDrawText(OfxDrawContextHandle context, const char* text, const OfxPointD* position, int alignment)
	{
		std::vector<DrawCall>* target = drawTarget(context);
		if (target == nullptr) {
			return kOfxStatFailed;
		}
		if (text == nullptr || position == nullptr) {
			return kOfxStatErrValue;
		}
		DrawCall call;
		call.op = "text";
		call.text = text;
		call.points.push_back({position->x, position->y});
		call.align = alignment;
		target->push_back(std::move(call));
		return kOfxStatOK;
	}

	/*! The dialog suite names no host, so the request goes to the one that vended it last. */
	static std::atomic<MiniHost*>& dialogHost()
	{
		static std::atomic<MiniHost*> host{nullptr};
		return host;
	}
	static OfxStatus requestDialog(void* userData)
	{
		MiniHost* host = dialogHost().load();
		if (host == nullptr) {
			return kOfxStatFailed;
		}
		std::lock_guard<std::mutex> lock(host->logMutex_);
		host->dialogs_.push_back(userData);
		return kOfxStatOK;
	}
	static OfxStatus notifyRedrawPending() { return kOfxStatOK; }

	static const void* fetchSuite(OfxPropertySetHandle hostProps, const char* suiteName, int suiteVersion)
	{
		MiniHost* host = hostFor(hostProps);
		if (host == nullptr || suiteName == nullptr) {
			return nullptr;
		}
		const std::string name(suiteName);
		const std::string versioned = name + ":" + std::to_string(suiteVersion);
		const std::set<std::string>& withheld = host->options().withheldSuites;
		if (withheld.count(name) != 0 || withheld.count(versioned) != 0) {
			return nullptr;
		}
		host->logAction("fetchSuite " + versioned);
		if (name == kOfxPropertySuite && suiteVersion == 1) {
			return PropSet::suite();
		}
		if (name == kOfxParameterSuite && suiteVersion == 1) {
			return ParamSet::suite();
		}
		if (name == kOfxImageEffectSuite && suiteVersion == 1) {
			static const OfxImageEffectSuiteV1 s = {&getPropertySet, &getParamSet, &clipDefine, &clipGetHandle, &clipGetPropertySet, &clipGetImage, &clipReleaseImage, &clipGetRegionOfDefinition, &abort, &imageMemoryAlloc, &imageMemoryFree, &imageMemoryLock, &imageMemoryUnlock};
			return &s;
		}
		if (name == kOfxMemorySuite && suiteVersion == 1) {
			static const OfxMemorySuiteV1 s = {&memoryAlloc, &memoryFree};
			return &s;
		}
		if (name == kOfxMultiThreadSuite && suiteVersion == 1) {
			static const OfxMultiThreadSuiteV1 real = {&multiThread, &multiThreadNumCPUs, &multiThreadIndex, &multiThreadIsSpawnedThread, &mutexCreate, &mutexDestroy, &mutexLock, &mutexUnLock, &mutexTryLock};
			static const OfxMultiThreadSuiteV1 dummy = {&multiThreadDummy, &multiThreadNumCPUs, &multiThreadIndex, &multiThreadIsSpawnedThread, &mutexCreate, &mutexDestroy, &mutexLock, &mutexUnLock, &mutexTryLock};
			return host->options().threadSuiteDummy ? &dummy : &real;
		}
		if (name == kOfxMessageSuite && suiteVersion == 1) {
			static const OfxMessageSuiteV1 s = {&message};
			return &s;
		}
		if (name == kOfxMessageSuite && suiteVersion == 2) {
			static const OfxMessageSuiteV2 good = {&message, &setPersistentMessage, &clearPersistentMessage};
			static const OfxMessageSuiteV2 broken = {&message, nullptr, nullptr};
			return host->options().messageV2Broken ? &broken : &good;
		}
		if (name == kOfxProgressSuite && suiteVersion == 1) {
			static const OfxProgressSuiteV1 s = {&progressStartV1, &progressUpdate, &progressEnd};
			return &s;
		}
		if (name == kOfxProgressSuite && suiteVersion == 2) {
			static const OfxProgressSuiteV2 s = {&progressStartV2, &progressUpdate, &progressEnd};
			return &s;
		}
		if (name == kOfxTimeLineSuite && suiteVersion == 1) {
			static const OfxTimeLineSuiteV1 s = {&getTime, &gotoTime, &getTimeBounds};
			return &s;
		}
		if (name == kOfxInteractSuite && suiteVersion == 1) {
			static const OfxInteractSuiteV1 s = {&interactSwapBuffers, &interactRedraw, &interactGetPropertySet};
			return &s;
		}
		if (name == kOfxParametricParameterSuite && suiteVersion == 1 && host->options().supportsParametric) {
			return ParamSet::parametricSuite();
		}
		if (name == kOfxDialogSuite && suiteVersion == 1 && host->options().dialogSuite) {
			static const OfxDialogSuiteV1 s = {&requestDialog, &notifyRedrawPending};
			dialogHost() = host;
			return &s;
		}
		if (name == nuke::kCameraSuite && suiteVersion == 1 && host->options().cameraSuite) {
			static const nuke::CameraSuiteV1 s = {&cameraDefine, &cameraGetHandle, &cameraGetPropertySet, &cameraGetParameter};
			return &s;
		}
		if (name == nuke::kPlaneSuite && suiteVersion == 1 && host->options().planeSuite >= 1) {
			static const nuke::PlaneSuiteV1 s = {&clipGetImagePlaneV1};
			return &s;
		}
		if (name == nuke::kPlaneSuite && suiteVersion == 2 && host->options().planeSuite >= 2) {
			static const nuke::PlaneSuiteV2 s = {&clipGetImagePlaneV2, &clipGetViewRegion, &getViewName, &getViewCount};
			return &s;
		}
		if (name == kOfxDrawSuite && suiteVersion == 1 && host->options().drawSuite) {
			static const OfxDrawSuiteV1 s = {&drawGetColour, &drawSetColour, &drawSetLineWidth, &drawSetLineStipple, &drawDraw, &drawDrawText};
			return &s;
		}
		return nullptr;
	}
};

// ---- HostOptions presets ------------------------------------------------------------------------

HostOptions HostOptions::spec()
{
	return HostOptions{};
}

HostOptions HostOptions::resolve21()
{
	HostOptions o;
	o.name = "DaVinciResolveLite";
	o.label = "DaVinci Resolve Lite";
	o.version = {21, 1, 1};
	o.versionLabel = "21.1.1";
	o.apiMajor = 1;
	o.apiMinor = 4;
	o.supportsTiles = false;
	o.supportsMultiResolution = false;
	o.supportsCustomInteract = false;
	o.supportsChoiceAnimation = true;
	o.supportsBooleanAnimation = true;
	o.supportsStringAnimation = false;
	o.supportsCustomAnimation = false;
	o.maxPages = 0;
	o.contexts = {"OfxImageEffectContextFilter", "OfxImageEffectContextGeneral", "OfxImageEffectContextGenerator", "OfxImageEffectContextTransition"};
	o.components = {"OfxImageComponentRGBA", "OfxImageComponentAlpha"};
	o.depths = {"OfxBitDepthByte", "OfxBitDepthShort", "OfxBitDepthFloat"};
	o.colorPageDropsCreationWrites = true;
	o.abortsOnEarlySyncRequest = true;
	o.dropsOutsideWrites = true;
	o.syncInsideSyncRequest = true;
	o.generatorOutputWithoutComponents = true;
	// Live scan of 21.1.1 free on 2026-10-14: parametric, OpenGL render, progress V2, and dialog
	// are absent; interact and the OFX 1.5 draw suite are present; Metal render is "true" on
	// macOS; the native-origin property is missing.
	o.withheldSuites = {"OfxParametricParameterSuite", "OfxImageEffectOpenGLRenderSuite", "OfxProgressSuite:2", "OfxDialogSuite"};
	o.withheldHostProps = {kOfxPropHostOSHandle};
	o.nativeOrigin.clear();
	o.metalRenderSupported = true;
	o.clipsAlwaysConnected = true;
	o.threadSuiteDummy = true;
	o.messageV2Broken = true;
	o.imageScaleAlwaysOne = true;
	o.nonConformantInstanceType = true;
	o.paramCopyNoOp = true;
	o.convertsNormalisedDefaults = false;
	o.changeInsideParamSet = true;
	o.framesNeededSkipsUnconnected = true;
	o.renderDespiteIdentity = true;
	o.noPluginHandleOnInstance = true;
	return o;
}

HostOptions HostOptions::nuke()
{
	HostOptions o;
	o.name = "uk.co.thefoundry.nuke";
	o.label = "Nuke";
	o.version = {15, 0, 0};
	o.versionLabel = "15.0";
	o.supportsTiles = true;
	o.supportsMultiResolution = true;
	o.supportsMultipleClipDepths = false;
	o.depths = {"OfxBitDepthFloat"};
	o.components = {"OfxImageComponentRGBA", "OfxImageComponentRGB", "OfxImageComponentAlpha"};
	o.supportsChoiceAnimation = true;
	o.supportsBooleanAnimation = true;
	o.supportsStringAnimation = true;
	o.supportsCustomAnimation = true;
	o.maxPages = 8;
	o.withheldSuites = {"OfxDialogSuite"};
	o.planeSuite = 1;       // Q-NUKE-004
	o.canTransform = true;  // Q-NUKE-003: Nuke states it and never asks.
	o.drawSuite = false;
	o.contexts = {"OfxImageEffectContextFilter", "OfxImageEffectContextGeneral", "OfxImageEffectContextGenerator", "OfxImageEffectContextTransition"};
	return o;
}

HostOptions HostOptions::natron()
{
	HostOptions o;
	o.name = "fr.inria.Natron";
	o.label = "Natron";
	o.version = {2, 5, 0};
	o.versionLabel = "2.5.0";
	o.supportsTiles = true;
	o.supportsMultiResolution = true;
	o.supportsMultipleClipDepths = true;
	o.components = {"OfxImageComponentRGBA", "OfxImageComponentRGB", "OfxImageComponentAlpha"};
	o.supportsChoiceAnimation = true;
	o.supportsBooleanAnimation = true;
	o.supportsStringAnimation = true;
	o.supportsCustomAnimation = true;
	o.supportsCustomInteract = true;
	o.supportsParametric = true;
	o.maxPages = 16;
	o.planeSuite = 2;
	o.canTransform = true;
	o.natronExtensions = true;
	o.drawSuite = false;
	o.contexts = {"OfxImageEffectContextFilter", "OfxImageEffectContextGeneral", "OfxImageEffectContextGenerator", "OfxImageEffectContextTransition"};
	return o;
}

// ---- MiniHost -----------------------------------------------------------------------------------

MiniHost::MiniHost(HostOptions options) : options_(std::move(options))
{
	fillHostProps();
	ofxHost_.host = hostProps_.handle();
	ofxHost_.fetchSuite = &HostSuites::fetchSuite;
	std::lock_guard<std::mutex> lock(hostTableMutex());
	hostTable()[&hostProps_] = this;
}

MiniHost::~MiniHost()
{
	if (loaded_) {
		unload();
	}
	MiniHost* self = this;
	HostSuites::dialogHost().compare_exchange_strong(self, nullptr);
	std::lock_guard<std::mutex> lock(hostTableMutex());
	hostTable().erase(&hostProps_);
}

void MiniHost::fillHostProps()
{
	PropSet& p = hostProps_;
	p.setString(kOfxPropType, kOfxTypeImageEffectHost);
	p.setString(kOfxPropName, options_.name);
	p.setString(kOfxPropLabel, options_.label);
	p.setInts(kOfxPropVersion, options_.version);
	p.setString(kOfxPropVersionLabel, options_.versionLabel);
	p.setInts(kOfxPropAPIVersion, {options_.apiMajor, options_.apiMinor});
	p.setInt(kOfxImageEffectHostPropIsBackground, 0);
	p.setInt(kOfxImageEffectPropSupportsOverlays, options_.supportsOverlays ? 1 : 0);
	p.setInt(kOfxImageEffectPropSupportsMultiResolution, options_.supportsMultiResolution ? 1 : 0);
	p.setInt(kOfxImageEffectPropSupportsTiles, options_.supportsTiles ? 1 : 0);
	p.setInt(kOfxImageEffectPropTemporalClipAccess, 1);
	p.setStrings(kOfxImageEffectPropSupportedComponents, options_.components);
	p.setStrings(kOfxImageEffectPropSupportedContexts, options_.contexts);
	p.setStrings(kOfxImageEffectPropSupportedPixelDepths, options_.depths);
	p.setInt(kOfxImageEffectPropSupportsMultipleClipDepths, options_.supportsMultipleClipDepths ? 1 : 0);
	p.setInt(kOfxImageEffectPropSupportsMultipleClipPARs, options_.supportsMultipleClipPARs ? 1 : 0);
	p.setInt(kOfxImageEffectPropSetableFrameRate, 0);
	p.setInt(kOfxImageEffectPropSetableFielding, 0);
	p.setInt(kOfxParamHostPropSupportsCustomInteract, options_.supportsCustomInteract ? 1 : 0);
	p.setInt(kOfxParamHostPropSupportsStringAnimation, options_.supportsStringAnimation ? 1 : 0);
	p.setInt(kOfxParamHostPropSupportsChoiceAnimation, options_.supportsChoiceAnimation ? 1 : 0);
	p.setInt(kOfxParamHostPropSupportsBooleanAnimation, options_.supportsBooleanAnimation ? 1 : 0);
	p.setInt(kOfxParamHostPropSupportsCustomAnimation, options_.supportsCustomAnimation ? 1 : 0);
	p.setInt(kOfxParamHostPropSupportsStrChoice, options_.supportsStrChoice ? 1 : 0);
	p.setInt(kOfxParamHostPropMaxParameters, options_.maxParameters);
	p.setInt(kOfxParamHostPropMaxPages, options_.maxPages);
	p.setInts(kOfxParamHostPropPageRowColumnCount, {0, 0});
	if (!options_.nativeOrigin.empty()) {
		p.setString(kOfxImageEffectHostPropNativeOrigin, options_.nativeOrigin);
	}
	p.setPointer(kOfxPropHostOSHandle, nullptr);
	p.setInt(kOfxImageEffectPropRenderQualityDraft, 1);
	p.setString(kOfxImageEffectPropMetalRenderSupported, options_.metalRenderSupported ? "true" : "false");
	p.setString(kOfxImageEffectPropCudaRenderSupported, options_.cudaRenderSupported ? "true" : "false");
	if (options_.cudaRenderSupported) {
		p.setString(kOfxImageEffectPropCudaStreamSupported, "true");
	}
	p.setString(kOfxImageEffectPropOpenCLRenderSupported, options_.openCLRenderSupported ? "true" : "false");
	p.setString(kOfxImageEffectPropOpenGLRenderSupported, "false");
	if (!options_.colourManagementStyle.empty()) {
		p.setString(kOfxImageEffectPropColourManagementStyle, options_.colourManagementStyle);
		p.setStrings(kOfxImageEffectPropColourManagementAvailableConfigs, {kOfxConfigIdentifier});
	}
	if (options_.planeSuite > 0) {
		p.setInt(nuke::kPropMultiPlanar, 1);
	}
	if (options_.canTransform) {
		p.setInt(nuke::kPropCanTransform, 1);
	}
	if (options_.natronExtensions) {
		for (const char* flag : {natron::kPropIsNatron, natron::kPropDynamicChoices, natron::kPropCascadingChoice, natron::kPropHostMasking, natron::kPropHostMixing, natron::kPropDescriptionIsMarkdown}) {
			p.setInt(flag, 1);
		}
		p.setString(natron::kPropChannelSelector, kOfxImageComponentRGBA);
		p.setStrings(natron::kPropNativeOverlays, {"NatronNativeOverlayType_Point2D_NatronNativeOverlayParameterHint_Position_NatronNativeOverlayParameterType_OfxParamTypeDouble2D"});
	}
	for (const std::string& name : options_.withheldHostProps) {
		p.withhold(name);
	}
}

void MiniHost::logAction(const std::string& line)
{
	std::lock_guard<std::mutex> lock(logMutex_);
	actionLog_.push_back(line);
}

std::vector<std::string> MiniHost::actionLog() const
{
	std::lock_guard<std::mutex> lock(logMutex_);
	return actionLog_;
}

void MiniHost::clearActionLog()
{
	std::lock_guard<std::mutex> lock(logMutex_);
	actionLog_.clear();
}

OfxStatus MiniHost::dispatch(const char* action, const void* handle, PropSet* inArgs, PropSet* outArgs)
{
	const ActionScope scope;
	if (plugin_ == nullptr || plugin_->mainEntry == nullptr) {
		return kOfxStatErrBadHandle;
	}
	logAction(action);
	return plugin_->mainEntry(action, handle, inArgs ? inArgs->handle() : nullptr, outArgs ? outArgs->handle() : nullptr);
}

OfxStatus MiniHost::load(OfxPlugin* plugin, const std::string& bundlePath)
{
	if (plugin == nullptr || plugin->setHost == nullptr || plugin->mainEntry == nullptr) {
		return kOfxStatErrBadHandle;
	}
	plugin_ = plugin;
	plugin_->setHost(&ofxHost_);
	logAction("setHost");
	descriptor_ = std::make_unique<EffectObject>(*this, false);
	descriptor_->props().setString(kOfxPropType, kOfxTypeImageEffect);
	descriptor_->props().setString(kOfxPluginPropFilePath, bundlePath);
	const OfxStatus status = dispatch(kOfxActionLoad, nullptr, nullptr, nullptr);
	loaded_ = status == kOfxStatOK || status == kOfxStatReplyDefault;
	return status;
}

OfxStatus MiniHost::describe()
{
	if (!loaded_) {
		return kOfxStatErrBadHandle;
	}
	OfxStatus status = dispatch(kOfxActionDescribe, descriptor_->handle(), nullptr, nullptr);
	if (status != kOfxStatOK && status != kOfxStatReplyDefault) {
		return status;
	}
	overlayEntry_ = nullptr;
	overlayVersion_ = 0;
	interactDescriptor_.reset();
	if (void* entry = descriptor_->props().getPointer(kOfxImageEffectPluginPropOverlayInteractV2)) {
		overlayEntry_ = reinterpret_cast<OfxPluginEntryPoint*>(entry);
		overlayVersion_ = 2;
	} else if (void* legacy = descriptor_->props().getPointer(kOfxImageEffectPluginPropOverlayInteractV1)) {
		overlayEntry_ = reinterpret_cast<OfxPluginEntryPoint*>(legacy);
		overlayVersion_ = 1;
	}
	if (overlayEntry_ != nullptr) {
		interactDescriptor_ = std::make_unique<InteractObject>(nullptr);
		interactDescriptor_->props.setString(kOfxPropType, "OfxTypeInteract");
		logAction("interact:describe");
		const OfxStatus interactStatus = overlayEntry_(kOfxActionDescribe, interactDescriptor_->handle(), nullptr, nullptr);
		if (interactStatus != kOfxStatOK && interactStatus != kOfxStatReplyDefault) {
			return interactStatus;
		}
	}
	const std::vector<std::string> wanted = descriptor_->props().getStrings(kOfxImageEffectPropSupportedContexts);
	describedContexts_.clear();
	contextDescriptors_.clear();
	for (const std::string& context : wanted) {
		if (std::find(options_.contexts.begin(), options_.contexts.end(), context) == options_.contexts.end()) {
			continue;
		}
		auto contextDescriptor = std::make_unique<EffectObject>(*this, false);
		contextDescriptor->props().setString(kOfxPropType, kOfxTypeImageEffect);
		contextDescriptor->props().setString(kOfxImageEffectPropContext, context);
		contextDescriptor->props().setString(kOfxPluginPropFilePath, descriptor_->props().getString(kOfxPluginPropFilePath));
		PropSet in;
		in.setString(kOfxImageEffectPropContext, context);
		status = dispatch(kOfxImageEffectActionDescribeInContext, contextDescriptor->handle(), &in, nullptr);
		if (status != kOfxStatOK && status != kOfxStatReplyDefault) {
			return status;
		}
		describedContexts_.push_back(context);
		contextDescriptors_[context] = std::move(contextDescriptor);
	}
	return kOfxStatOK;
}

OfxStatus MiniHost::unload()
{
	if (!loaded_) {
		return kOfxStatOK;
	}
	const OfxStatus status = dispatch(kOfxActionUnload, nullptr, nullptr, nullptr);
	loaded_ = false;
	return status;
}

OfxStatus MiniHost::sendDialog(void* userData)
{
	return dispatch(kOfxActionDialog, userData, nullptr, nullptr);
}

OfxStatus MiniHost::runDialogs()
{
	std::vector<void*> waiting;
	{
		std::lock_guard<std::mutex> lock(logMutex_);
		waiting.swap(dialogs_);
	}
	OfxStatus status = kOfxStatReplyDefault;
	for (void* userData : waiting) {
		status = sendDialog(userData);
	}
	return status;
}

PropSet* MiniHost::descriptorProps() const
{
	return descriptor_ ? &descriptor_->props() : nullptr;
}

std::vector<std::string> MiniHost::describedContexts() const
{
	return describedContexts_;
}

const ParamSet* MiniHost::contextParams(const std::string& context) const
{
	auto it = contextDescriptors_.find(context);
	return it == contextDescriptors_.end() ? nullptr : &it->second->params();
}

std::vector<std::string> MiniHost::contextClips(const std::string& context) const
{
	std::vector<std::string> out;
	auto it = contextDescriptors_.find(context);
	if (it == contextDescriptors_.end()) {
		return out;
	}
	for (const auto& clip : it->second->clips()) {
		out.push_back(clip->name());
	}
	return out;
}

PropSet* MiniHost::contextClipProps(const std::string& context, const std::string& name) const
{
	auto it = contextDescriptors_.find(context);
	if (it == contextDescriptors_.end()) {
		return nullptr;
	}
	for (const auto& clip : it->second->clips()) {
		if (clip->name() == name) {
			return &clip->props();
		}
	}
	return nullptr;
}

namespace {

struct ContextRule {
	const char* context;
	std::vector<const char*> clips;
	const char* parameter;
};

const std::vector<ContextRule>& contextRules()
{
	static const std::vector<ContextRule> rules{
	    {kOfxImageEffectContextFilter, {kOfxImageEffectSimpleSourceClipName}, nullptr},
	    {kOfxImageEffectContextGenerator, {}, nullptr},
	    {kOfxImageEffectContextTransition, {kOfxImageEffectTransitionSourceFromClipName, kOfxImageEffectTransitionSourceToClipName}, kOfxImageEffectTransitionParamName},
	    {kOfxImageEffectContextRetimer, {kOfxImageEffectSimpleSourceClipName}, kOfxImageEffectRetimerParamName},
	    {kOfxImageEffectContextPaint, {kOfxImageEffectSimpleSourceClipName, "Brush"}, nullptr},
	};
	return rules;
}

}  // namespace

std::vector<std::string> MiniHost::contextProblems() const
{
	std::vector<std::string> out;
	for (const ContextRule& rule : contextRules()) {
		const auto described = contextDescriptors_.find(rule.context);
		if (described == contextDescriptors_.end()) {
			continue;
		}
		const std::string where = std::string(rule.context) + ": ";
		for (const char* name : rule.clips) {
			PropSet* clip = contextClipProps(rule.context, name);
			if (clip == nullptr) {
				out.push_back(where + "clip " + name + " is missing");
			} else if (clip->getInt(kOfxImageClipPropOptional, 0) != 0) {
				out.push_back(where + "clip " + name + " is optional");
			} else if (std::string_view(name) == "Brush" && clip->getStrings(kOfxImageEffectPropSupportedComponents) != std::vector<std::string>{kOfxImageComponentAlpha}) {
				out.push_back(where + "clip Brush takes more than alpha");
			}
		}
		for (const auto& clip : described->second->clips()) {
			const bool required = std::any_of(rule.clips.begin(), rule.clips.end(), [&clip](const char* name) { return clip->name() == name; });
			if (!clip->isOutput() && !required && clip->props().getInt(kOfxImageClipPropOptional, 0) == 0) {
				out.push_back(where + "clip " + clip->name() + " is not optional");
			}
		}
		if (rule.parameter != nullptr) {
			const Param* param = described->second->params().find(rule.parameter);
			if (param == nullptr || param->type() != kOfxParamTypeDouble) {
				out.push_back(where + "the double " + rule.parameter + " is missing");
			}
		}
	}
	return out;
}

/*! A default the plug-in states as a fraction of the project becomes pixels in an instance. */
static void placeNormalisedDefaults(ParamSet& params, double width, double height)
{
	for (const std::unique_ptr<Param>& param : params.params()) {
		if (param->props().getString(kOfxParamPropDefaultCoordinateSystem) != kOfxParamCoordinatesNormalised) {
			continue;
		}
		std::vector<double> value = param->numericValueAt(0);
		const std::string measure = param->props().getString(kOfxParamPropDoubleType);
		if (value.size() == 1) {
			value[0] *= measure == kOfxParamDoubleTypeY || measure == kOfxParamDoubleTypeYAbsolute ? height : width;
		} else if (value.size() == 2) {
			value = {value[0] * width, value[1] * height};
		}
		param->setNumericValue(value);
	}
}

std::unique_ptr<Instance> MiniHost::createInstance(const std::string& context, const Project& project, const std::string& resolvePage, const std::function<void(ParamSet&)>& restore)
{
	auto it = contextDescriptors_.find(context);
	if (it == contextDescriptors_.end()) {
		return nullptr;
	}
	EffectObject& contextDescriptor = *it->second;
	auto object = std::make_unique<EffectObject>(*this, true);
	PropSet& p = object->props();
	p.setString(kOfxPropType, options_.nonConformantInstanceType ? kOfxTypeImageEffect : kOfxTypeImageEffectInstance);
	p.setString(kOfxImageEffectPropContext, context);
	if (!options_.noPluginHandleOnInstance) {
		p.setPointer(kOfxImageEffectPropPluginHandle, descriptor_->handle());
	}
	const double width = project.width;
	const double height = project.height;
	p.setDoubles(kOfxImageEffectPropProjectSize, {width, height});
	p.setDoubles(kOfxImageEffectPropProjectOffset, {0.0, 0.0});
	p.setDoubles(kOfxImageEffectPropProjectExtent, {width, height});
	p.setDouble(kOfxImageEffectPropProjectPixelAspectRatio, project.pixelAspect);
	p.setDouble(kOfxImageEffectInstancePropEffectDuration, project.lastFrame - project.firstFrame + 1);
	p.setDouble(kOfxImageEffectPropFrameRate, project.frameRate);
	p.setDoubles(kOfxImageEffectPropFrameRange, {project.firstFrame, project.lastFrame});
	p.setInt(kOfxPropIsInteractive, 0);
	p.setInt(kOfxImageEffectInstancePropSequentialRender, 0);
	p.setPointer(kOfxPropInstanceData, nullptr);
	object->setParams(contextDescriptor.params().instantiate());
	for (const auto& entry : contextDescriptor.cameras) {
		CameraObject& camera = object->cameras[entry.first];
		camera.name = entry.first;
		camera.props.copyValuesFrom(entry.second.props);
		camera.props.setInt(kOfxImageClipPropConnected, 0);
	}
	if (!options_.noNeedsSyncing) {
		object->params().props().setInt(kOfxPropParamSetNeedsSyncing, 0);
	}
	if (options_.convertsNormalisedDefaults) {
		placeNormalisedDefaults(object->params(), width, height);
	}
	if (restore) {
		restore(object->params());
	}
	// The host controls these two: a transition runs over the whole range, and a retimer plays its
	// source at normal speed until a test says otherwise.
	if (Param* progress = context == kOfxImageEffectContextTransition ? object->params().find(kOfxImageEffectTransitionParamName) : nullptr) {
		progress->setNumericValue({0.0});
		progress->setNumericValueAt(project.firstFrame, {0.0});
		if (project.lastFrame > project.firstFrame) {
			progress->setNumericValueAt(project.lastFrame, {1.0});
		}
	}
	if (Param* sourceTime = context == kOfxImageEffectContextRetimer ? object->params().find(kOfxImageEffectRetimerParamName) : nullptr) {
		sourceTime->setNumericValue({project.firstFrame});
		sourceTime->setNumericValueAt(project.firstFrame, {project.firstFrame});
		if (project.lastFrame > project.firstFrame) {
			sourceTime->setNumericValueAt(project.lastFrame, {project.lastFrame});
		}
	}
	for (const auto& clip : contextDescriptor.clips()) {
		Clip* instanceClip = object->defineClip(clip->name());
		PropSet& cp = instanceClip->props();
		cp.setInt(kOfxImageClipPropOptional, clip->props().getInt(kOfxImageClipPropOptional, 0));
		cp.setInt(kOfxImageClipPropIsMask, clip->props().getInt(kOfxImageClipPropIsMask, 0));
		cp.setStrings(kOfxImageEffectPropSupportedComponents, clip->props().getStrings(kOfxImageEffectPropSupportedComponents));
		cp.setString(kOfxImageEffectPropPixelDepth, kOfxBitDepthFloat);
		cp.setString(kOfxImageEffectPropComponents, kOfxImageComponentRGBA);
		cp.setString(kOfxImageClipPropUnmappedPixelDepth, kOfxBitDepthFloat);
		cp.setString(kOfxImageClipPropUnmappedComponents, kOfxImageComponentRGBA);
		cp.setString(kOfxImageEffectPropPreMultiplication, kOfxImagePreMultiplied);
		cp.setDouble(kOfxImagePropPixelAspectRatio, project.pixelAspect);
		cp.setDouble(kOfxImageEffectPropFrameRate, project.frameRate);
		cp.setDoubles(kOfxImageEffectPropFrameRange, {project.firstFrame, project.lastFrame});
		cp.setString(kOfxImageClipPropFieldOrder, kOfxImageFieldNone);
		cp.setInt(kOfxImageClipPropConnected, instanceClip->isOutput() || options_.clipsAlwaysConnected ? 1 : 0);
		if (options_.emptyClipsStateRegion) {
			instanceClip->emptyRegion = RectD{0, 0, project.width * project.pixelAspect, static_cast<double>(project.height)};
		}
		cp.setDoubles(kOfxImageEffectPropUnmappedFrameRange, {project.firstFrame, project.lastFrame});
		cp.setDouble(kOfxImageEffectPropUnmappedFrameRate, project.frameRate);
		cp.setInt(kOfxImageClipPropContinuousSamples, 0);
	}
	std::unique_ptr<Instance> instance(new Instance(*this, std::move(object), context, project));
	instance->setColourspace(options_.colourspace);
	if (options_.changeInsideParamSet) {
		// A parameter whose change is being delivered is not reported again, so a plug-in that
		// answers a change by setting the same parameter ends.
		Instance* target = instance.get();
		target->object_->params().pluginSetObserver = [target, active = std::make_shared<std::set<std::string>>()](const std::string& name) {
			if (!active->insert(name).second) {
				return;
			}
			target->instanceChanged(name, 0, kOfxChangePluginEdited);
			active->erase(name);
		};
	}
	if (options_.syncInsideSyncRequest) {
		instance->object_->params().props().pluginIntObserver = [target = instance.get()](const std::string& name, int value) {
			if (syncingInstance == target && name == kOfxPropParamSetNeedsSyncing && value != 0) {
				// Once for each save. What Resolve does when the inner sync asks again is not known.
				syncingInstance = nullptr;
				target->dispatch(kOfxActionSyncPrivateData, nullptr, nullptr);
				syncingInstance = target;
			}
		};
	}
	if (!resolvePage.empty()) {
		// Resolve states the page on the instance and passes the action no arguments.
		instance->object_->props().setString("OfxImageEffectPropResolvePage", resolvePage);
	}
	std::map<Param*, std::string> texts;
	if (options_.colorPageDropsCreationWrites && resolvePage == "Color") {
		for (const auto& param : instance->object_->params().params()) {
			if (param->isString()) {
				texts[param.get()] = param->stringValueAt(0);
			}
		}
	}
	const OfxStatus status = instance->dispatch(kOfxActionCreateInstance, nullptr, nullptr);
	if (!texts.empty()) {
		for (const auto& [param, text] : texts) {
			param->setStringValue(text);
		}
	}
	if (status != kOfxStatOK && status != kOfxStatReplyDefault) {
		instance->object_->instance = nullptr;
		return nullptr;
	}
	for (const auto& param : instance->object_->params().params()) {
		instance->recordSaved(*param);
	}
	if (options().firstKeyAddsKeyNow) {
		instance->object_->params().firstKeyTime = [target = instance.get()] { return target->currentTime(); };
	}
	instance->object_->params().pluginWriteObserver = [target = instance.get()](const Param& param) {
		if (actionDepth > 0 || !target->host_.options().dropsOutsideWrites) {
			target->recordSaved(param);
		}
	};
	if (overlayEntry_ != nullptr && options_.supportsOverlays) {
		auto interact = std::make_unique<InteractObject>(instance.get());
		PropSet& ip = interact->props;
		ip.setString(kOfxPropType, "OfxTypeInteractInstance");
		ip.setPointer(kOfxPropEffectInstance, instance->effectHandle());
		ip.setPointer(kOfxPropInstanceData, nullptr);
		ip.setDoubles(kOfxInteractPropPixelScale, {1.0, 1.0});
		ip.setDoubles(kOfxInteractPropBackgroundColour, {0.0, 0.0, 0.0});
		ip.setInt(kOfxInteractPropBitDepth, interactDescriptor_ ? interactDescriptor_->props.getInt(kOfxInteractPropBitDepth, 8) : 8);
		ip.setInt(kOfxInteractPropHasAlpha, interactDescriptor_ ? interactDescriptor_->props.getInt(kOfxInteractPropHasAlpha, 0) : 0);
		instance->interact_ = std::move(interact);
		instance->overlayVersion_ = overlayVersion_;
		logAction("interact:createInstance");
		const OfxStatus interactStatus = overlayEntry_(kOfxActionCreateInstance, instance->interact_->handle(), nullptr, nullptr);
		if (interactStatus != kOfxStatOK && interactStatus != kOfxStatReplyDefault) {
			instance->interact_.reset();
			instance->overlayVersion_ = 0;
		}
	}
	return instance;
}

// ---- Instance -----------------------------------------------------------------------------------

Instance::Instance(MiniHost& host, std::unique_ptr<EffectObject> object, std::string context, Project project)
: host_(host), object_(std::move(object)), context_(std::move(context)), project_(project)
{
	object_->instance = this;
}

Instance::~Instance()
{
	if (interact_ && host_.options().destroysEffectBeforeOverlay && object_ && object_->instance != nullptr) {
		dispatch(kOfxActionDestroyInstance, nullptr, nullptr);
		object_->instance = nullptr;
		overlayDraw();
	}
	if (interact_ && host_.overlayEntry_ != nullptr) {
		// The interact instance goes before the effect instance it belongs to.
		host_.logAction("interact:destroyInstance");
		host_.overlayEntry_(kOfxActionDestroyInstance, interact_->handle(), nullptr, nullptr);
		interact_.reset();
	}
	if (object_ && object_->instance != nullptr) {
		dispatch(kOfxActionDestroyInstance, nullptr, nullptr);
	}
}

int Instance::editDepth() const
{
	return object_->params().editDepth;
}

std::vector<std::string> Instance::editNames() const
{
	return object_->params().editNames;
}

OfxStatus Instance::interactDispatch(const char* action, PropSet* inArgs)
{
	if (!interact_ || host_.overlayEntry_ == nullptr) {
		return kOfxStatErrBadHandle;
	}
	host_.logAction(std::string("interact:") + action);
	const ActionScope scope;
	return host_.overlayEntry_(action, interact_->handle(), inArgs ? inArgs->handle() : nullptr, nullptr);
}

void Instance::fillInteractArgs(PropSet& in, Time time) const
{
	in.setPointer(kOfxPropEffectInstance, object_->handle());
	in.setDouble(kOfxPropTime, time);
	in.setDoubles(kOfxImageEffectPropRenderScale, {1.0, 1.0});
	in.setDoubles(kOfxInteractPropPixelScale, {pixelScale_.x, pixelScale_.y});
	in.setDoubles(kOfxInteractPropBackgroundColour, {0.0, 0.0, 0.0});
	// Q-OFX-ANY-010: the viewport size left the 1.5 headers; hosts still send it.
	in.setInts("OfxInteractPropViewportSize", {project_.width, project_.height});
	if (screenPixelRatio_ > 0.0) {
		in.setDouble("OfxInteractPropScreenPixelRatio", screenPixelRatio_);
	}
}

OfxStatus Instance::overlayDraw(Time time, Point2D pixelScale)
{
	pixelScale_ = pixelScale;
	drawCalls_.clear();
	PropSet in;
	fillInteractArgs(in, time);
	if (overlayVersion_ == 2) {
		in.setPointer(kOfxInteractPropDrawContext, &drawCalls_);
	}
	currentDrawCalls = &drawCalls_;
	const OfxStatus status = interactDispatch(kOfxInteractActionDraw, &in);
	currentDrawCalls = nullptr;
	return status == kOfxStatReplyDefault ? kOfxStatOK : status;
}

OfxStatus Instance::overlayPenDown(Point2D canonical, Time time, double pressure)
{
	PropSet in;
	fillInteractArgs(in, time);
	in.setDoubles(kOfxInteractPropPenPosition, {canonical.x, canonical.y});
	in.setInts(kOfxInteractPropPenViewportPosition, {static_cast<int>(canonical.x), static_cast<int>(canonical.y)});
	in.setDouble(kOfxInteractPropPenPressure, pressure);
	return interactDispatch(kOfxInteractActionPenDown, &in);
}

OfxStatus Instance::overlayPenMotion(Point2D canonical, Time time, double pressure)
{
	PropSet in;
	fillInteractArgs(in, time);
	in.setDoubles(kOfxInteractPropPenPosition, {canonical.x, canonical.y});
	in.setInts(kOfxInteractPropPenViewportPosition, {static_cast<int>(canonical.x), static_cast<int>(canonical.y)});
	in.setDouble(kOfxInteractPropPenPressure, pressure);
	return interactDispatch(kOfxInteractActionPenMotion, &in);
}

OfxStatus Instance::overlayPenUp(Point2D canonical, Time time, double pressure)
{
	PropSet in;
	fillInteractArgs(in, time);
	in.setDoubles(kOfxInteractPropPenPosition, {canonical.x, canonical.y});
	in.setInts(kOfxInteractPropPenViewportPosition, {static_cast<int>(canonical.x), static_cast<int>(canonical.y)});
	in.setDouble(kOfxInteractPropPenPressure, pressure);
	return interactDispatch(kOfxInteractActionPenUp, &in);
}

OfxStatus Instance::overlayKeyDown(int keySymbol, const std::string& keyString, Time time)
{
	PropSet in;
	fillInteractArgs(in, time);
	in.setInt(kOfxPropKeySym, keySymbol);
	in.setString(kOfxPropKeyString, keyString);
	return interactDispatch(kOfxInteractActionKeyDown, &in);
}

OfxStatus Instance::overlayKeyUp(int keySymbol, const std::string& keyString, Time time)
{
	PropSet in;
	fillInteractArgs(in, time);
	in.setInt(kOfxPropKeySym, keySymbol);
	in.setString(kOfxPropKeyString, keyString);
	return interactDispatch(kOfxInteractActionKeyUp, &in);
}

OfxStatus Instance::overlayGainFocus(Time time)
{
	PropSet in;
	fillInteractArgs(in, time);
	return interactDispatch(kOfxInteractActionGainFocus, &in);
}

OfxStatus Instance::overlayLoseFocus(Time time)
{
	PropSet in;
	fillInteractArgs(in, time);
	return interactDispatch(kOfxInteractActionLoseFocus, &in);
}

void Instance::recordSaved(const Param& param)
{
	std::unique_ptr<Param> copy = param.instantiate();
	copy->copyValueFrom(param);
	std::lock_guard<std::mutex> lock(mutex_);
	saved_[param.name()] = std::move(copy);
}

void Instance::copySavedTo(ParamSet& params) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	for (const auto& [name, value] : saved_) {
		if (Param* target = params.find(name)) {
			target->copyValueFrom(*value);
		}
	}
}

OfxStatus Instance::dispatch(const char* action, PropSet* inArgs, PropSet* outArgs)
{
	if (std::string_view(action) == kOfxImageEffectActionRender) {
		rendered_ = true;
	}
	const OfxStatus status = host_.dispatch(action, object_->handle(), inArgs, outArgs);
	if (host_.options().abortsOnEarlySyncRequest && !rendered_ && std::string_view(action) != kOfxActionDestroyInstance && object_->params().props().getInt(kOfxPropParamSetNeedsSyncing, 0) != 0) {
		aborted_ = true;
	}
	return aborted_ ? kOfxStatErrFatal : status;
}

PropSet& Instance::props()
{
	return object_->props();
}

OfxImageEffectHandle Instance::effectHandle() const noexcept
{
	return object_->handle();
}

OfxStatus Instance::instanceChanged(const std::string& paramName, Time time, const char* reason)
{
	PropSet in;
	in.setString(kOfxPropType, kOfxTypeParameter);
	in.setString(kOfxPropName, paramName);
	in.setString(kOfxPropChangeReason, reason);
	in.setDouble(kOfxPropTime, time);
	in.setDoubles(kOfxImageEffectPropRenderScale, {1.0, 1.0});
	OfxStatus status = dispatch(kOfxActionBeginInstanceChanged, &in, nullptr);
	if (status != kOfxStatOK && status != kOfxStatReplyDefault) {
		return status;
	}
	status = dispatch(kOfxActionInstanceChanged, &in, nullptr);
	const OfxStatus end = dispatch(kOfxActionEndInstanceChanged, &in, nullptr);
	if (status == kOfxStatReplyDefault) {
		status = kOfxStatOK;
	}
	return status != kOfxStatOK ? status : (end == kOfxStatReplyDefault ? kOfxStatOK : end);
}

OfxStatus Instance::clipChanged(const std::string& clipName, Time time)
{
	PropSet in;
	in.setString(kOfxPropType, kOfxTypeClip);
	in.setString(kOfxPropName, clipName);
	in.setString(kOfxPropChangeReason, kOfxChangeUserEdited);
	in.setDouble(kOfxPropTime, time);
	in.setDoubles(kOfxImageEffectPropRenderScale, {1.0, 1.0});
	dispatch(kOfxActionBeginInstanceChanged, &in, nullptr);
	const OfxStatus status = dispatch(kOfxActionInstanceChanged, &in, nullptr);
	dispatch(kOfxActionEndInstanceChanged, &in, nullptr);
	return status == kOfxStatReplyDefault ? kOfxStatOK : status;
}

OfxStatus Instance::syncPrivateData()
{
	const Instance* const outer = std::exchange(syncingInstance, this);
	const OfxStatus s = dispatch(kOfxActionSyncPrivateData, nullptr, nullptr);
	syncingInstance = outer;
	return s == kOfxStatReplyDefault ? kOfxStatOK : s;
}

bool Instance::prepareToSave()
{
	PropSet& set = object_->params().props();
	const bool stated = set.has(kOfxPropParamSetNeedsSyncing);
	if (stated && set.getInt(kOfxPropParamSetNeedsSyncing, 0) == 0) {
		return false;
	}
	syncPrivateData();
	if (stated) {
		set.setInt(kOfxPropParamSetNeedsSyncing, 0);
	}
	return true;
}

OfxStatus Instance::purgeCaches()
{
	const OfxStatus s = dispatch(kOfxActionPurgeCaches, nullptr, nullptr);
	return s == kOfxStatReplyDefault ? kOfxStatOK : s;
}

OfxStatus Instance::beginInstanceEdit()
{
	const OfxStatus s = dispatch(kOfxActionBeginInstanceEdit, nullptr, nullptr);
	return s == kOfxStatReplyDefault ? kOfxStatOK : s;
}

OfxStatus Instance::endInstanceEdit()
{
	const OfxStatus s = dispatch(kOfxActionEndInstanceEdit, nullptr, nullptr);
	return s == kOfxStatReplyDefault ? kOfxStatOK : s;
}

OfxStatus Instance::openGLContextAttached()
{
	return dispatch(kOfxActionOpenGLContextAttached, nullptr, nullptr);
}

OfxStatus Instance::openGLContextDetached()
{
	return dispatch(kOfxActionOpenGLContextDetached, nullptr, nullptr);
}

OfxStatus Instance::renderInOpenGL(const RenderRequest& request)
{
	const RectI window = request.window.empty() ? RectI{0, 0, project_.width, project_.height} : request.window;
	PropSet in;
	in.setDouble(kOfxPropTime, request.time);
	in.setDoubles(kOfxImageEffectPropRenderScale, {request.renderScale.x, request.renderScale.y});
	in.setInts(kOfxImageEffectPropRenderWindow, {window.x1, window.y1, window.x2, window.y2});
	in.setString(kOfxImageEffectPropFieldToRender, fieldName(request.field));
	in.setInt(kOfxImageEffectPropOpenGLEnabled, 1);
	return renderAction(in);
}

OfxStatus Instance::renderAction(PropSet& in)
{
	const PropSet* descriptor = host_.descriptorProps();
	const std::string safety = descriptor == nullptr ? kOfxImageEffectRenderFullySafe : descriptor->getString(kOfxImageEffectPluginRenderThreadSafety, kOfxImageEffectRenderInstanceSafe);
	std::unique_lock<std::recursive_mutex> turn;
	if (!host_.options().ignoresThreadSafety && safety != kOfxImageEffectRenderFullySafe) {
		turn = std::unique_lock<std::recursive_mutex>(safety == kOfxImageEffectRenderUnsafe ? host_.renderMutex_ : renderMutex_);
	}
	renders_.enter();
	host_.renders_.enter();
	const OfxStatus status = dispatch(kOfxImageEffectActionRender, &in, nullptr);
	host_.renders_.leave();
	renders_.leave();
	return status;
}

OfxStatus Instance::timeDomain(FrameRange& out)
{
	PropSet outArgs;
	outArgs.setDoubles(kOfxImageEffectPropFrameRange, {out.first, out.last});
	const OfxStatus status = dispatch(kOfxImageEffectActionGetTimeDomain, nullptr, &outArgs);
	const std::vector<double> range = outArgs.getDoubles(kOfxImageEffectPropFrameRange);
	if (status == kOfxStatOK && range.size() == 2) {
		out = {range[0], range[1]};
	}
	return status;
}

OfxStatus Instance::outputColourspace(const std::vector<std::string>& preferred, std::string& out)
{
	PropSet in;
	in.setStrings(kOfxImageClipPropPreferredColourspaces, preferred);
	PropSet outArgs;
	outArgs.setString(kOfxImageClipPropColourspace, out);
	const OfxStatus status = dispatch(kOfxImageEffectActionGetOutputColourspace, &in, &outArgs);
	if (status == kOfxStatOK) {
		out = outArgs.getString(kOfxImageClipPropColourspace, out);
	}
	return status;
}

Param* Instance::param(const std::string& name) const
{
	return object_->params().find(name);
}

std::vector<std::string> Instance::paramNames() const
{
	std::vector<std::string> out;
	for (const auto& p : object_->params().params()) {
		out.push_back(p->name());
	}
	return out;
}

void Instance::setParam(const std::string& name, const std::vector<double>& value, Time time, bool keyframe)
{
	if (Param* p = param(name)) {
		if (keyframe) {
			p->setNumericValueAt(time, value);
		} else {
			p->setNumericValue(value);
		}
		recordSaved(*p);
	}
}

void Instance::setStringParam(const std::string& name, const std::string& value)
{
	if (Param* p = param(name)) {
		p->setStringValue(value);
		recordSaved(*p);
	}
}

void Instance::setInputAt(const std::string& clipName, Time time, std::shared_ptr<const ImageBuffer> image)
{
	if (Clip* clip = object_->clip(clipName)) {
		clip->setImageAt(time, std::move(image));
	}
}

void Instance::setInputSource(const std::string& clipName, ImageSource source)
{
	if (Clip* clip = object_->clip(clipName)) {
		clip->setSource(std::move(source));
		clip->props().setInt(kOfxImageClipPropConnected, 1);
	}
}

void Instance::setInput(const std::string& clipName, std::shared_ptr<const ImageBuffer> image)
{
	Clip* clip = object_->clip(clipName);
	if (clip == nullptr) {
		return;
	}
	clip->setImage(std::move(image));
	clip->props().setInt(kOfxImageClipPropConnected, 1);
	if (std::shared_ptr<const ImageBuffer> img = clip->image()) {
		clip->props().setString(kOfxImageEffectPropPixelDepth, depthName(img->desc().depth));
		clip->props().setString(kOfxImageEffectPropComponents, componentsName(img->desc().components));
		clip->props().setString(kOfxImageClipPropUnmappedPixelDepth, depthName(img->desc().depth));
		clip->props().setString(kOfxImageClipPropUnmappedComponents, componentsName(img->desc().components));
		clip->props().setString(kOfxImageEffectPropPreMultiplication, premultName(img->desc().premultiplication));
	}
}

void Instance::setPlane(const std::string& clipName, const std::string& plane, std::shared_ptr<const ImageBuffer> image, int view)
{
	Clip* clip = object_->clip(clipName);
	if (clip == nullptr) {
		return;
	}
	clip->setPlane(plane, view, std::move(image));
	std::vector<std::string> present = clip->props().getStrings(nuke::kClipPropPlanesPresent);
	if (present.empty()) {
		present.emplace_back(nuke::kPlaneColour);
	}
	if (std::find(present.begin(), present.end(), plane) == present.end()) {
		present.push_back(plane);
	}
	clip->props().setStrings(nuke::kClipPropPlanesPresent, present);
}

void Instance::setCamera(const std::string& name, std::map<std::string, std::vector<double>> parameters)
{
	const auto it = object_->cameras.find(name);
	if (it != object_->cameras.end()) {
		it->second.props.setInt(kOfxImageClipPropConnected, parameters.empty() ? 0 : 1);
		it->second.parameters = std::move(parameters);
	}
}

OfxStatus Instance::transform(Time time, Point2D renderScale, std::vector<double>& matrix, std::string& clip, Field field)
{
	PropSet in;
	in.setDouble(kOfxPropTime, time);
	in.setDoubles(kOfxImageEffectPropRenderScale, {renderScale.x, renderScale.y});
	in.setString(kOfxImageEffectPropFieldToRender, fieldName(field));
	PropSet out;
	const OfxStatus status = dispatch(nuke::kActionGetTransform, &in, &out);
	matrix = out.getDoubles(nuke::kPropMatrix);
	clip = out.getString(kOfxPropName, "");
	return status;
}

void Instance::setColourspace(const std::string& name)
{
	// The negotiated style is the plug-in's when the host offers one. A plug-in that declared
	// none receives no colourspace names.
	const PropSet* descriptor = host_.descriptorProps();
	const std::string declared = descriptor == nullptr ? std::string(kOfxImageEffectColourManagementNone) : descriptor->getString(kOfxImageEffectPropColourManagementStyle, kOfxImageEffectColourManagementNone);
	const bool managed = !host_.options().colourManagementStyle.empty() && declared != kOfxImageEffectColourManagementNone;
	object_->props().setString(kOfxImageEffectPropColourManagementStyle, managed ? host_.options().colourManagementStyle : std::string(kOfxImageEffectColourManagementNone));
	if (!managed) {
		return;
	}
	object_->props().setString(kOfxImageEffectPropColourManagementConfig, kOfxConfigIdentifier);
	for (const auto& clip : object_->clips()) {
		if (clip->props().getInt(kOfxImageClipPropIsMask, 0) == 0) {
			clip->props().setString(kOfxImageClipPropColourspace, name);
		}
	}
}

PropSet* Instance::clipProps(const std::string& clipName)
{
	Clip* clip = object_->clip(clipName);
	return clip == nullptr ? nullptr : &clip->props();
}

void Instance::disconnect(const std::string& clipName)
{
	Clip* clip = object_->clip(clipName);
	if (clip == nullptr) {
		return;
	}
	clip->setImage(nullptr);
	clip->props().setInt(kOfxImageClipPropConnected, host_.options().clipsAlwaysConnected ? 1 : 0);
}

bool Instance::isConnected(const std::string& clipName) const
{
	Clip* clip = object_->clip(clipName);
	return clip != nullptr && clip->image() != nullptr;
}

OfxStatus Instance::clipPreferences()
{
	PropSet out;
	const OfxStatus status = dispatch(kOfxImageEffectActionGetClipPreferences, nullptr, &out);
	frameVarying_ = status == kOfxStatOK && out.getInt(kOfxImageEffectFrameVarying, 0) != 0;
	if (status == kOfxStatOK) {
		for (const auto& clip : object_->clips()) {
			const std::string components = out.getString("OfxImageClipPropComponents_" + clip->name(), "");
			if (!components.empty()) {
				clip->props().setString(kOfxImageEffectPropComponents, components);
			}
			const std::string depth = out.getString("OfxImageClipPropDepth_" + clip->name(), "");
			if (!depth.empty()) {
				clip->props().setString(kOfxImageEffectPropPixelDepth, depth);
			}
		}
	}
	return status == kOfxStatReplyDefault ? kOfxStatOK : status;
}

OfxStatus Instance::framesNeeded(Time time, std::map<std::string, std::vector<FrameRange>>& frames)
{
	PropSet in;
	in.setDouble(kOfxPropTime, time);
	PropSet outArgs;
	std::vector<std::string> names;
	for (const auto& clip : object_->clips()) {
		if (clip->isOutput()) {
			continue;
		}
		const std::string name = "OfxImageClipPropFrameRange_" + clip->name();
		if (host_.options().framesNeededSkipsUnconnected && !isConnected(clip->name())) {
			outArgs.makeReadOnly(name);
			continue;
		}
		outArgs.setDoubles(name, {time, time});
		names.push_back(clip->name());
	}
	const OfxStatus status = dispatch(kOfxImageEffectActionGetFramesNeeded, &in, &outArgs);
	frames.clear();
	for (const std::string& clip : names) {
		const std::vector<double> values = outArgs.getDoubles("OfxImageClipPropFrameRange_" + clip);
		std::vector<FrameRange>& ranges = frames[clip];
		for (std::size_t i = 0; i + 1 < values.size(); i += 2) {
			ranges.push_back(FrameRange{values[i], values[i + 1]});
		}
	}
	lastFramesNeededRejects_ = outArgs.rejectedWrites;
	return status;
}

OfxStatus Instance::regionsOfInterest(Time time, Point2D renderScale, const RectD& region, std::map<std::string, RectD>& regions)
{
	PropSet in;
	in.setDouble(kOfxPropTime, time);
	in.setDoubles(kOfxImageEffectPropRenderScale, {renderScale.x, renderScale.y});
	in.setDoubles(kOfxImageEffectPropRegionOfInterest, {region.x1, region.y1, region.x2, region.y2});
	const std::string prefix = "OfxImageClipPropRoI_";
	PropSet outArgs;
	for (const auto& clip : object_->clips()) {
		if (!clip->isOutput()) {
			outArgs.setDoubles(prefix + clip->name(), {region.x1, region.y1, region.x2, region.y2});
		}
	}
	const OfxStatus status = dispatch(kOfxImageEffectActionGetRegionsOfInterest, &in, &outArgs);
	regions.clear();
	for (const auto& clip : object_->clips()) {
		if (const std::vector<double> r = outArgs.getDoubles(prefix + clip->name()); !clip->isOutput() && r.size() == 4) {
			regions[clip->name()] = {r[0], r[1], r[2], r[3]};
		}
	}
	return status;
}

OfxStatus Instance::regionOfDefinition(Time time, Point2D renderScale, RectD& out)
{
	PropSet in;
	in.setDouble(kOfxPropTime, time);
	in.setDoubles(kOfxImageEffectPropRenderScale, {renderScale.x, renderScale.y});
	PropSet outArgs;
	const OfxStatus status = dispatch(kOfxImageEffectActionGetRegionOfDefinition, &in, &outArgs);
	if (status == kOfxStatOK) {
		const std::vector<double> rod = outArgs.getDoubles(kOfxImageEffectPropRegionOfDefinition);
		if (rod.size() == 4) {
			out = RectD{rod[0], rod[1], rod[2], rod[3]};
			return kOfxStatOK;
		}
	}
	if (status != kOfxStatOK && status != kOfxStatReplyDefault) {
		return status;
	}
	RectD rod;
	bool any = false;
	const Param* sourceTime = context_ == kOfxImageEffectContextRetimer ? object_->params().find(kOfxImageEffectRetimerParamName) : nullptr;
	for (const auto& clip : object_->clips()) {
		if (clip->isOutput()) {
			continue;
		}
		// A retimer's default covers its source on both sides of the source time.
		const bool retimed = sourceTime != nullptr && clip->name() == kOfxImageEffectSimpleSourceClipName;
		const Time at = retimed ? sourceTime->numericValueAt(time).front() : time;
		for (const Time frame : {std::floor(at), std::ceil(at)}) {
			bool timed = false;
			if (std::shared_ptr<const ImageBuffer> image = retimed ? clip->imageAt(frame, timed) : clip->image()) {
				const RectD canonical = toCanonical(image->desc().bounds, image->desc().renderScale, image->desc().pixelAspect);
				rod = any ? rod.unite(canonical) : canonical;
				any = true;
			}
		}
	}
	if (!any) {
		rod = RectD{0, 0, static_cast<double>(project_.width), static_cast<double>(project_.height)};
	}
	out = rod;
	return kOfxStatOK;
}

bool Instance::isIdentity(Time time, Point2D renderScale, const RectI& window, std::string& clip, Time& identityTime)
{
	PropSet in;
	in.setDouble(kOfxPropTime, time);
	in.setDoubles(kOfxImageEffectPropRenderScale, {renderScale.x, renderScale.y});
	in.setInts(kOfxImageEffectPropRenderWindow, {window.x1, window.y1, window.x2, window.y2});
	in.setString(kOfxImageEffectPropFieldToRender, kOfxImageFieldNone);
	PropSet out;
	const OfxStatus status = dispatch(kOfxImageEffectActionIsIdentity, &in, &out);
	if (status != kOfxStatOK) {
		return false;
	}
	clip = out.getString(kOfxPropName, "");
	identityTime = out.getDouble(kOfxPropTime, time);
	return true;
}

RenderResult Instance::render(const RenderRequest& request)
{
	RenderResult result;
	const double sx = request.renderScale.x > 0 ? request.renderScale.x : 1.0;
	const double sy = request.renderScale.y > 0 ? request.renderScale.y : 1.0;
	const RectI projectFrame{0, 0, static_cast<int>(std::lround(project_.width * sx / project_.pixelAspect)), static_cast<int>(std::lround(project_.height * sy))};
	const RectI window = request.window.empty() ? projectFrame : request.window;
	ImageDesc desc;
	desc.bounds = window;
	desc.regionOfDefinition = projectFrame.unite(window);
	desc.depth = request.depth;
	desc.components = request.components;
	desc.premultiplication = request.premultiplication;
	desc.pixelAspect = project_.pixelAspect;
	desc.field = request.field;
	desc.renderScale = {sx, sy};
	result.image = ImageBuffer(desc);
	object_->clip(kOfxImageEffectOutputClipName)->props().setString(kOfxImageEffectPropPixelDepth, depthName(request.depth));
	object_->clip(kOfxImageEffectOutputClipName)->props().setString(kOfxImageEffectPropComponents, componentsName(request.components));

	result.status = clipPreferences();
	if (result.status != kOfxStatOK) {
		return result;
	}
	RectD rod;
	result.status = regionOfDefinition(request.time, {sx, sy}, rod);
	if (result.status != kOfxStatOK) {
		return result;
	}
	if (host_.options().supportsMultiResolution) {
		// The image states the effect's own region, however small the window is. An endless side ends with the
		// project, and a window beyond the region extends it.
		const RectD project{0, 0, static_cast<double>(project_.width), static_cast<double>(project_.height)};
		rod.x1 = rod.x1 <= kOfxFlagInfiniteMin ? project.x1 : rod.x1;
		rod.y1 = rod.y1 <= kOfxFlagInfiniteMin ? project.y1 : rod.y1;
		rod.x2 = rod.x2 >= kOfxFlagInfiniteMax ? project.x2 : rod.x2;
		rod.y2 = rod.y2 >= kOfxFlagInfiniteMax ? project.y2 : rod.y2;
		desc.regionOfDefinition = toPixels(rod, {sx, sy}, project_.pixelAspect).unite(window);
		result.image = ImageBuffer(desc);
	}
	std::string identityClip;
	Time identityTime = request.time;
	if (isIdentity(request.time, {sx, sy}, window, identityClip, identityTime) && !host_.options().renderDespiteIdentity) {
		result.wasIdentity = true;
		result.identityClip = identityClip;
		result.identityTime = identityTime;
		Clip* clip = object_->clip(identityClip);
		bool timed = false;
		if (std::shared_ptr<const ImageBuffer> image = clip ? clip->imageAt(identityTime, timed) : nullptr) {
			result.image.view().copyFrom(image->view());
		}
		return result;
	}

	// GPU frames: upload the inputs, allocate the output, and hand the plug-in the host's queue.
	std::map<const ImageBuffer*, void*> gpuInputHandles;
	void* gpuOutputHandle = nullptr;
	void* gpuQueue = nullptr;
#if defined(OFXGRIP_HAS_METAL)
	std::shared_ptr<metal::MetalContext> metalContext;
	std::vector<metal::MetalBuffer> metalBuffers;
	metal::MetalBuffer metalOutput;
	if (request.gpu == GpuApi::Metal && host_.options().metalRenderSupported) {
		PropSet* descriptor = host_.descriptorProps();
		const bool pluginSupportsMetal = descriptor != nullptr && descriptor->getString(kOfxImageEffectPropMetalRenderSupported, "false") == "true";
		if (pluginSupportsMetal) {
			metalContext = metal::MetalContext::systemDefault();
		}
	}
	if (metalContext) {
		for (const auto& clip : object_->clips()) {
			if (clip->isOutput()) {
				continue;
			}
			for (const std::shared_ptr<const ImageBuffer>& image : clip->images()) {
				metalBuffers.push_back(metalContext->newBuffer(image->bytes().size(), image->bytes().data()));
				gpuInputHandles[image.get()] = metalBuffers.back().handle();
			}
		}
		metalOutput = metalContext->newBuffer(result.image.bytes().size());
		gpuOutputHandle = metalOutput.handle();
		gpuQueue = metalContext->queue();
		result.gpu = GpuApi::Metal;
	}
#endif
#if defined(OFXGRIP_HAS_OPENCL)
	std::shared_ptr<opencl::OpenCLContext> openclContext;
	std::vector<opencl::OpenCLBuffer> openclBuffers;
	opencl::OpenCLBuffer openclOutput;
	if (request.gpu == GpuApi::OpenCL && host_.options().openCLRenderSupported && result.gpu == GpuApi::None) {
		PropSet* descriptor = host_.descriptorProps();
		const bool pluginSupportsOpenCL = descriptor != nullptr && descriptor->getString(kOfxImageEffectPropOpenCLRenderSupported, "false") == "true";
		if (pluginSupportsOpenCL) {
			openclContext = opencl::OpenCLContext::systemDefault();
		}
	}
	if (openclContext) {
		for (const auto& clip : object_->clips()) {
			if (clip->isOutput()) {
				continue;
			}
			for (const std::shared_ptr<const ImageBuffer>& image : clip->images()) {
				openclBuffers.push_back(openclContext->newBuffer(image->bytes().size(), image->bytes().data()));
				gpuInputHandles[image.get()] = openclBuffers.back().handle();
			}
		}
		openclOutput = openclContext->newBuffer(result.image.bytes().size());
		gpuOutputHandle = openclOutput.handle();
		gpuQueue = openclContext->queue();
		result.gpu = GpuApi::OpenCL;
	}
#endif
	std::shared_ptr<CudaDevice> cudaDevice;
	if (request.gpu == GpuApi::Cuda && host_.options().cudaRenderSupported && desc.components == Components::RGBA) {
		PropSet* descriptor = host_.descriptorProps();
		if (descriptor != nullptr && descriptor->getString(kOfxImageEffectPropCudaRenderSupported, "false") == "true") {
			cudaDevice = host_.options().cudaDevice ? host_.options().cudaDevice : CudaDevice::systemDefault();
			if (cudaDevice && descriptor->getString(kOfxImageEffectPropCudaStreamSupported, "false") == "true") {
				gpuQueue = cudaDevice->stream();
			}
		}
	}
	const CudaDevice::Current cudaCurrent(cudaDevice.get());
	std::vector<CudaDevice::Buffer> cudaBuffers;
	CudaDevice::Buffer cudaOutput;
	if (cudaDevice) {
		result.gpu = GpuApi::Cuda;
		Error e = cudaCurrent.ok() ? cudaDevice->upload(result.image.bytes().data(), result.image.bytes().size(), cudaOutput) : Error::make(ErrorCode::HostCall, "The CUDA context did not become current");
		for (const auto& clip : object_->clips()) {
			if (clip->isOutput()) {
				continue;
			}
			for (const std::shared_ptr<const ImageBuffer>& image : clip->images()) {
				CudaDevice::Buffer buffer;
				if (!e) {
					const auto upload = host_.options().cudaLateInputs && gpuQueue == nullptr ? &CudaDevice::uploadLate : &CudaDevice::upload;
					e = ((*cudaDevice).*upload)(image->bytes().data(), image->bytes().size(), buffer);
				}
				gpuInputHandles[image.get()] = buffer.handle();
				cudaBuffers.push_back(std::move(buffer));
			}
		}
		if (e) {
			result.status = kOfxStatFailed;
			return result;
		}
		gpuOutputHandle = cudaOutput.handle();
	}

	PropSet seq;
	seq.setDoubles(kOfxImageEffectPropFrameRange, {request.time, request.time});
	seq.setDouble(kOfxImageEffectPropFrameStep, 1.0);
	seq.setInt(kOfxPropIsInteractive, request.interactive ? 1 : 0);
	seq.setDoubles(kOfxImageEffectPropRenderScale, {sx, sy});
	seq.setInt(kOfxImageEffectPropSequentialRenderStatus, 0);
	seq.setInt(kOfxImageEffectPropInteractiveRenderStatus, request.interactive ? 1 : 0);
	seq.setInt(kOfxImageEffectPropRenderQualityDraft, request.draft ? 1 : 0);
	seq.setInt(kOfxImageEffectPropMetalEnabled, result.gpu == GpuApi::Metal ? 1 : 0);
	if (result.gpu == GpuApi::Metal) {
		seq.setPointer(kOfxImageEffectPropMetalCommandQueue, gpuQueue);
	}
	seq.setInt(kOfxImageEffectPropOpenCLEnabled, result.gpu == GpuApi::OpenCL ? 1 : 0);
	if (result.gpu == GpuApi::OpenCL) {
		seq.setPointer(kOfxImageEffectPropOpenCLCommandQueue, gpuQueue);
	}
	seq.setInt(kOfxImageEffectPropCudaEnabled, result.gpu == GpuApi::Cuda ? 1 : 0);
	if (result.gpu == GpuApi::Cuda && gpuQueue != nullptr) {
		seq.setPointer(kOfxImageEffectPropCudaStream, gpuQueue);
	}
	OfxStatus status = dispatch(kOfxImageEffectActionBeginSequenceRender, &seq, nullptr);
	if (status != kOfxStatOK && status != kOfxStatReplyDefault) {
		result.status = status;
		return result;
	}

	std::vector<RectI> tiles;
	const PropSet* described = host_.descriptorProps();
	const bool takesTiles = described == nullptr || described->getInt(kOfxImageEffectPropSupportsTiles, 1) != 0;
	if (request.tileSize <= 0 || !takesTiles) {
		tiles.push_back(window);
	} else {
		for (int y = window.y1; y < window.y2; y += request.tileSize) {
			for (int x = window.x1; x < window.x2; x += request.tileSize) {
				tiles.push_back(RectI{x, y, std::min(x + request.tileSize, window.x2), std::min(y + request.tileSize, window.y2)});
			}
		}
	}
	result.tileCount = static_cast<int>(tiles.size());
	result.tileStatuses.assign(tiles.size(), kOfxStatOK);

	for (const std::string& plane : request.planes) {
		if (plane == nuke::kPlaneColour) {
			continue;
		}
		Clip* source = object_->clip(kOfxImageEffectSimpleSourceClipName);
		const std::shared_ptr<const ImageBuffer> same = source != nullptr ? source->plane(plane, request.view) : nullptr;
		ImageDesc planeDesc = desc;
		planeDesc.components = same ? same->desc().components : Components::XY;
		result.planes.emplace(plane, ImageBuffer(planeDesc));
	}

	std::atomic<std::size_t> next{0};
	auto worker = [&]() {
		// A host makes its CUDA context current on each thread that renders.
		const CudaDevice::Current current(cudaDevice.get());
		for (std::size_t i = next.fetch_add(1); i < tiles.size(); i = next.fetch_add(1)) {
			RenderTask task;
			task.instance = this;
			task.output = &result.image;
			task.tile = tiles[i];
			task.renderScale = {sx, sy};
			task.field = request.field;
			task.gpu = result.gpu;
			task.gpuOutput = gpuOutputHandle;
			task.gpuInputs = &gpuInputHandles;
			task.planes = &result.planes;
			task.view = request.view;
			PropSet in;
			in.setDouble(kOfxPropTime, request.time);
			in.setDoubles(kOfxImageEffectPropRenderScale, {sx, sy});
			in.setInts(kOfxImageEffectPropRenderWindow, {task.tile.x1, task.tile.y1, task.tile.x2, task.tile.y2});
			in.setString(kOfxImageEffectPropFieldToRender, fieldName(request.field));
			in.setInt(kOfxImageEffectPropRenderQualityDraft, request.draft ? 1 : 0);
			in.setInt(kOfxPropIsInteractive, request.interactive ? 1 : 0);
			in.setInt(kOfxImageEffectPropSequentialRenderStatus, 0);
			in.setInt(kOfxImageEffectPropInteractiveRenderStatus, request.interactive ? 1 : 0);
			in.setInt(kOfxImageEffectPropOpenGLEnabled, 0);
			in.setInt(kOfxImageEffectPropMetalEnabled, result.gpu == GpuApi::Metal ? 1 : 0);
			if (result.gpu == GpuApi::Metal) {
				in.setPointer(kOfxImageEffectPropMetalCommandQueue, gpuQueue);
			}
			in.setInt(kOfxImageEffectPropCudaEnabled, result.gpu == GpuApi::Cuda ? 1 : 0);
			if (result.gpu == GpuApi::Cuda && gpuQueue != nullptr) {
				in.setPointer(kOfxImageEffectPropCudaStream, gpuQueue);
			}
			in.setInt(kOfxImageEffectPropOpenCLEnabled, result.gpu == GpuApi::OpenCL ? 1 : 0);
			if (result.gpu == GpuApi::OpenCL) {
				in.setPointer(kOfxImageEffectPropOpenCLCommandQueue, gpuQueue);
			}
			if (!request.planes.empty()) {
				in.setStrings(nuke::kPropRenderPlanes, request.planes);
			}
			if (request.view != 0) {
				in.setInt(nuke::kPropView, request.view);
			}
			currentTask = &task;
			const OfxStatus tileStatus = renderAction(in);
			currentTask = nullptr;
			result.tileStatuses[i] = tileStatus == kOfxStatReplyDefault ? kOfxStatOK : tileStatus;
		}
	};
	const PropSet* declared = host_.descriptorProps();
	const bool oneAtATime = !host_.options().ignoresThreadSafety && declared != nullptr && declared->getInt(kOfxImageEffectPluginPropHostFrameThreading, 1) == 0;
	const unsigned threads = oneAtATime ? 1u : std::max(1u, std::min(request.threads, static_cast<unsigned>(tiles.size())));
	std::vector<std::thread> pool;
	for (unsigned t = 1; t < threads; ++t) {
		pool.emplace_back(worker);
	}
	worker();
	for (std::thread& t : pool) {
		t.join();
	}

	status = dispatch(kOfxImageEffectActionEndSequenceRender, &seq, nullptr);
	if (status != kOfxStatOK && status != kOfxStatReplyDefault) {
		result.status = status;
	}
#if defined(OFXGRIP_HAS_METAL)
	if (metalContext) {
		// The plug-in commits without waiting (ofxGPURender.h); the host waits before it reads.
		if (Error e = metalContext->waitIdle()) {
			result.status = kOfxStatFailed;
		} else {
			std::memcpy(result.image.bytes().data(), metalOutput.contents(), result.image.bytes().size());
		}
	}
#endif
#if defined(OFXGRIP_HAS_OPENCL)
	if (openclContext) {
		if (Error e = openclContext->finish(); e || openclContext->read(openclOutput.handle(), 0, result.image.bytes().size(), result.image.bytes().data())) {
			result.status = kOfxStatFailed;
		}
	}
#endif
	if (cudaDevice) {
		// Without a stream the plug-in waited itself, and its copies are on the default stream.
		if (cudaDevice->finish(gpuQueue) || cudaDevice->read(cudaOutput, result.image.bytes().data(), result.image.bytes().size())) {
			result.status = kOfxStatFailed;
		}
	}
	return result;
}

std::vector<std::string> Instance::messages() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return messages_;
}

std::string Instance::persistentMessage() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return persistentMessage_;
}

std::vector<double> Instance::progressUpdates() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return progress_;
}

// ---- helpers ------------------------------------------------------------------------------------

std::vector<double> numericValue(const Instance& instance, const std::string& name, Time time)
{
	Param* p = instance.param(name);
	return p == nullptr ? std::vector<double>{} : p->numericValueAt(time);
}

std::string stringValue(const Instance& instance, const std::string& name, Time time)
{
	Param* p = instance.param(name);
	return p == nullptr ? std::string() : p->stringValueAt(time);
}

std::shared_ptr<ImageBuffer> makeRampImage(int width, int height, BitDepth depth, Components components)
{
	ImageDesc desc;
	desc.bounds = RectI{0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = depth;
	desc.components = components;
	desc.premultiplication = Premultiplication::Premultiplied;
	auto image = std::make_shared<ImageBuffer>(desc);
	ImageView view = image->view();
	const std::size_t n = componentCount(components);
	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {
			std::uint8_t* px = view.pixel(x, y);
			const float r = width > 1 ? static_cast<float>(x) / static_cast<float>(width - 1) : 0.0f;
			const float g = height > 1 ? static_cast<float>(y) / static_cast<float>(height - 1) : 0.0f;
			const float values[4] = {r, g, 0.5f, 1.0f};
			for (std::size_t c = 0; c < n; ++c) {
				writeComponent(px, depth, c, components == Components::Alpha ? 1.0f : values[c]);
			}
		}
	}
	return image;
}

}  // namespace minihost
OFXGRIP_NAMESPACE_END
