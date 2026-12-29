// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectDescriptor.hpp
	@brief What a native effect declares about itself, and about each context it supports.

	Introduced in OfxGrip 0.5.0. A descriptor records the declaration. The framework writes the
	record to the host when the host describes the effect, and reads it again when it creates an
	instance, so one description serves both.
*/
#pragma once

#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/core/ParameterType.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/effect/ExtensionProperty.hpp>
#include <ofxgrip/ofx/effect/ParamSetDescriptor.hpp>

#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! Whether an instance renders its frames in order. */
enum class SequentialRender : std::uint8_t {
	No = 0,
	Required,
	Preferred,
};

/*! The effect descriptor. The defaults describe a CPU filter that is safe to render on any
    thread. */
struct EffectDescriptor {
	/*! Where the host found the bundle, in UTF-8: `pathFromText` makes a path of it. The framework
	    fills it in before `describe`, and it is empty when the host does not tell. */
	std::string bundlePath;
	/*! Where to say what the description leaves out on this machine. Null in a descriptor the framework
	    did not make. */
	LogService* log{nullptr};
	std::string label;
	std::string shortLabel;   /*!< Empty uses `label`. */
	std::string grouping;     /*!< The menu group. A slash starts a subgroup. */
	std::string description;
	std::vector<EffectKind> contexts{EffectKind::Filter};
	std::vector<BitDepth> depths{BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float};
	/*! How many renders may run at once. The host is told, and the framework keeps it with a lock
	    (`EffectLock`). Neither covers state that one frame leaves for the next, because the host
	    chooses the order of the frames, nor a member changed on the bands of `forEachBand`. */
	ThreadSafety threadSafety{ThreadSafety::FullySafe};
	/*! Whether the host may render parts of one frame at once. It counts for a `FullySafe` effect. */
	bool hostFrameThreading{true};
	bool singleInstance{false};
	SequentialRender sequentialRender{SequentialRender::No};
	bool tiles{true};
	bool multiResolution{true};
	bool multipleClipDepths{false};
	bool multipleClipPixelAspects{false};
	/*! The effect reads frames at other times. Also declared when a clip has temporal access. */
	bool temporalAccess{false};
	/*! The image changes with the time while the inputs and the parameters stay the same, as particles
	    and a time code do. A host may keep one frame of any other effect and show it at every time.
	    `ClipPreferences::frameVarying` states it for one instance. Introduced in OfxGrip 0.5.0. */
	bool frameVarying{false};
	/*! The names of the parameters that `ImageEffect::clipPreferences` reads. The host asks again after a
	    change of one. Introduced in OfxGrip 0.5.0. */
	std::vector<std::string> clipPreferencesParams;
	bool fieldRenderTwiceAlways{false};
	bool cpuRender{true};
	bool metalRender{false};
	bool cudaRender{false};
	bool cudaStream{false};
	bool openCLRender{false};
	bool openGLRender{false};
	/*! The effect draws an overlay (`ImageEffect::createOverlay`). */
	bool overlay{false};
	/*! The effect reads the colourspace of its frames. `RenderInfo::colourspace` then holds the
	    host's name for it. `ColorSpaceMenu` serves a host that names none. */
	bool colourManagement{false};
	/*! The modules under `ext/` make them. */
	std::vector<ExtensionProperty> extensionProperties;
};

/*! How a host hands an interlaced clip to the effect. */
enum class FieldExtraction : std::uint8_t {
	Doubled = 0,
	Single,
	Both,
};

/*! One input clip of a context. */
struct ClipDeclaration {
	std::string name;
	std::string label;   /*!< Empty uses the name. */
	std::vector<Components> components{Components::RGBA};
	bool optional{false};
	bool mask{false};
	bool temporalAccess{false};
	bool tiles{true};
	FieldExtraction fieldExtraction{FieldExtraction::Doubled};
	std::vector<ExtensionProperty> extensionProperties;
	bool operator==(const ClipDeclaration&) const = default;
};

/*! Names an input clip. */
struct ClipHandle {
	std::string name;
	explicit operator bool() const noexcept { return !name.empty(); }
};

class ClipBuilder {
public:
	explicit ClipBuilder(ClipDeclaration& declaration) : declaration_(&declaration) {}
	ClipBuilder& label(std::string text) { declaration_->label = std::move(text); return *this; }
	ClipBuilder& components(std::vector<Components> list) { declaration_->components = std::move(list); return *this; }
	ClipBuilder& optional(bool on = true) { declaration_->optional = on; return *this; }
	ClipBuilder& mask(bool on = true) { declaration_->mask = on; return *this; }
	/*! The effect reads the clip at other times, through `RenderFrame::inputAt`. */
	ClipBuilder& temporalAccess(bool on = true) { declaration_->temporalAccess = on; return *this; }
	ClipBuilder& tiles(bool on) { declaration_->tiles = on; return *this; }
	ClipBuilder& fieldExtraction(FieldExtraction value) { declaration_->fieldExtraction = value; return *this; }
	ClipBuilder& extension(ExtensionProperty property) { declaration_->extensionProperties.push_back(std::move(property)); return *this; }
	operator ClipHandle() const { return {declaration_->name}; }  // NOLINT(google-explicit-constructor)

private:
	ClipDeclaration* declaration_;
};

/*! Why the framework has an effect describe a context. */
enum class DescribePurpose : std::uint8_t {
	Check = 0,  /*!< The effect is described, and the framework checks every context. */
	Host,       /*!< The host gets the description. */
	Instance,   /*!< A new instance fills its handles. */
};

/*! One context of an effect.
    @discussion OpenFX fixes some clips and parameters per context. The context supplies them:
    `Source` in a filter, a retimer, and a paint effect; `Brush`, alpha only, in a paint effect;
    `SourceFrom` and `SourceTo` in a transition; `Transition` and `SourceTime`, which the host
    controls. A generator and a general effect start without clips. Every context has `Output`. */
class ContextDescriptor {
public:
	ContextDescriptor(EffectKind context, const HostProfile& host, ParameterIds& ids, std::string bundlePath = {}, DescribePurpose purpose = DescribePurpose::Instance);

	EffectKind context() const noexcept { return context_; }
	/*! The declaration is the same for every purpose. A call that tells others about the description
	    asks for it. */
	DescribePurpose purpose() const noexcept { return purpose_; }
	/*! The host the effect is described to. Ask `has(Quirk)` and `capabilities`. */
	const HostProfile& host() const noexcept { return host_; }
	/*! Where the host found the bundle, in UTF-8, or empty when it does not tell. */
	const std::string& bundlePath() const noexcept { return bundlePath_; }
	/*! A parameter as the host was told about it, or null in the host's own description and for a host
	    that kept an older one. A component whose declaration depends on the machine repeats it: an
	    instance that declares anything else is refused. Introduced in OfxGrip 0.5.0. */
	const ParamDeclaration* described(std::string_view name) const noexcept;
	void setDescribed(std::shared_ptr<const std::deque<ParamDeclaration>> params) noexcept { described_ = std::move(params); }
	/*! Whether the host has a parameter type, or a type the framework stores its values in. */
	bool supports(ParamType type) const noexcept;

	ParamSetDescriptor& params() noexcept { return params_; }
	const ParamSetDescriptor& params() const noexcept { return params_; }
	/*! A clip the context supplies, or one added earlier. */
	ClipBuilder clip(std::string_view name);
	/*! Adds an input clip. OpenFX requires it to be optional outside the General context, so the
	    clip starts optional there. */
	ClipBuilder addClip(std::string name);
	const std::deque<ClipDeclaration>& clips() const noexcept { return clips_; }
	std::vector<std::string> clipNames() const;
	/*! Puts the named clips first, in this order. A host numbers its inputs by it. */
	void orderClips(const std::vector<std::string>& names);
	/*! The components the effect can make. The default is RGBA and alpha. */
	void outputComponents(std::vector<Components> components) { outputComponents_ = std::move(components); }
	const std::vector<Components>& outputComponents() const noexcept { return outputComponents_; }
	const std::vector<std::unique_ptr<Component>>& components() const noexcept { return components_; }
	/*! The parameter the host controls: `Transition` in a transition, `SourceTime` in a retimer.
	    Declaring it puts its value in the snapshot. Any other context rejects the call. */
	NumericBuilder<double> contextParameter();

	/*! Adds a component. It declares its own clips and parameters during the call. The reference
	    is valid for the life of the effect object. */
	template <typename T, typename... Args>
	T& add(Args&&... args)
	{
		static_assert(std::is_base_of_v<Component, T>, "a component derives from Component");
		auto component = std::make_unique<T>(std::forward<Args>(args)...);
		T& reference = *component;
		components_.push_back(std::move(component));
		reference.describe(*this);
		return reference;
	}
	std::vector<std::unique_ptr<Component>> takeComponents() { return std::move(components_); }

	/*! Checks the declaration and gives every parameter its identifier. */
	Error finish();
	/*! Lets the components change what the host gets. */
	void prepareForHost();

private:
	ClipDeclaration& supply(const char* name);
	EffectKind context_;
	DescribePurpose purpose_;
	const HostProfile& host_;
	std::string bundlePath_;
	std::shared_ptr<const std::deque<ParamDeclaration>> described_;
	ParamSetDescriptor params_;
	std::deque<ClipDeclaration> clips_;
	std::deque<ClipDeclaration> rejected_;
	std::vector<Components> outputComponents_{Components::RGBA, Components::Alpha};
	std::vector<std::unique_ptr<Component>> components_;
};

OFXGRIP_NAMESPACE_END
