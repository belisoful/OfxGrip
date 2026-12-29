// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectFeature.hpp
	@brief A part that works beside an effect: a licence, an About menu, visibility rules.

	Introduced in OfxGrip 0.5.0. `Effect::setup` adds features to the descriptor. A feature declares
	parameters of its own and runs around the effect's hooks:

	| Hook | Runs |
	| --- | --- |
	| `setup`, `declareParams` | After the effect's |
	| `paramsDeclared` | After every declaration |
	| `sequenceCreated`, `sequenceRestored`, `sequenceRenamed`, `paramChanged`, `prepare` | Before the effect's |
	| `updateParamsUI`, `preRender`, `sequenceDestroyed` | After the effect's |
	| `watermark` | After the effect's render |

	Features run by priority, the lowest first, and in the order they were added where it is equal. A
	feature is one object per process, as an effect is. The hooks from `sequenceCreated` on are const, and
	several threads call them at once. A feature that keeps shared state guards it with a lock of its own,
	and holds that lock in no call to the host.

	An error of a feature is an error of the effect. A feature whose failure should not stop the effect
	logs it and returns success.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectDescriptor.hpp>
#include <ofxgrip/adapters/aegrip/ParamEdit.hpp>
#include <ofxgrip/adapters/aegrip/PreRender.hpp>
#include <ofxgrip/core/Watermark.hpp>
#include <ofxgrip/ofx/components/Priority.hpp>

#include <optional>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::kPriorityChannelSelect;
using ofxgrip::kPriorityDefault;
using ofxgrip::kPriorityFirst;
using ofxgrip::kPriorityFrameworkCapture;
using ofxgrip::kPriorityFrameworkFlush;
using ofxgrip::kPriorityFrameworkReconstruct;
using ofxgrip::kPriorityLast;
using ofxgrip::kPriorityMaskMix;
using ofxgrip::kPriorityUnpremultiply;

/*! A part that works beside an effect. OfxGrip's own `Component` is one object per applied effect, and a
    feature adds one with `EffectDescriptor::component`. */
class EffectFeature {
public:
	EffectFeature() = default;
	virtual ~EffectFeature() = default;
	EffectFeature(const EffectFeature&) = delete;
	EffectFeature& operator=(const EffectFeature&) = delete;

	virtual int priority() const noexcept { return kPriorityDefault; }

	/*! Changes the declaration, for example to state an entry of `state` or to add a component of OfxGrip.
	    It adds no feature. Main thread, once. */
	virtual void setup(EffectDescriptor& descriptor) { (void)descriptor; }
	/*! Declares parameters. The disk IDs 9991 to 9999 are allowed here. Main thread, once. */
	virtual void declareParams(ParamDeclarations& params) { (void)params; }
	/*! Edits the declarations of the effect and of every feature. Main thread, once. */
	virtual void paramsDeclared(ParamDeclarations& params) { (void)params; }
	/*! The host is about to unload the effect. Main thread, once. */
	virtual void teardown() {}

	virtual Error sequenceCreated(Instance& instance) const
	{
		(void)instance;
		return Error::none();
	}
	virtual Error sequenceRestored(Instance& instance) const
	{
		(void)instance;
		return Error::none();
	}
	virtual void sequenceDestroyed(const Instance& instance) const { (void)instance; }
	/*! The applied effect has an identifier of its own from now on: a duplicate, or an effect from a
	    project, at the user's first change. `from` is the identifier its copies had until then. Another
	    applied effect can still use `from`. Main thread. */
	virtual void sequenceRenamed(const std::string& from, const Instance& instance) const
	{
		(void)from;
		(void)instance;
	}
	/*! The user changed a parameter that notifies, or clicked a button. Every feature sees every change,
	    and an error keeps the rest from it. Main thread. */
	virtual Error paramChanged(ParamChange& change) const
	{
		(void)change;
		return Error::none();
	}
	/*! A control in a panel or over the layer is about to write a parameter. The host reports no change for
	    it. It runs at the first write of each parameter in an event, and an error refuses the write. Main
	    thread. */
	virtual Error controlWrites(ParameterId id, ParamWriter& params) const
	{
		(void)id;
		(void)params;
		return Error::none();
	}
	/*! An instance was made or a parameter changed. The descriptor states `updatesParameterUI`. Main
	    thread. */
	virtual Error updateParamsUI(ParamAppearance& params, const Instance& instance) const
	{
		(void)params;
		(void)instance;
		return Error::none();
	}
	/*! Changes the values a render sees before the effect's `preRender` reads them, with
	    `PreRender::replaceValue`. Any thread. */
	virtual Error prepare(PreRender& pre) const
	{
		(void)pre;
		return Error::none();
	}
	/*! Keeps a value for the render. Any thread. */
	virtual Error preRender(PreRender& pre) const
	{
		(void)pre;
		return Error::none();
	}
	/*! The mark to draw over the output of this render, or none. It depends on the snapshot alone. Any
	    thread. */
	virtual std::optional<WatermarkConfiguration> watermark(const RenderSnapshot& snapshot) const
	{
		(void)snapshot;
		return std::nullopt;
	}
};

OFXGRIP_AEGRIP_NAMESPACE_END
