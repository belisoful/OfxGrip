// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CurvesProbe.cpp
	@brief A test effect whose curves are edited in the plug-in's window.

	The effect applies a luma curve to all three channels and then one curve to each. "Edit Curves"
	opens the window with a `CurveSetEditor`. The log states each step a live run checks
	(Docs/Testing.md). The effect also takes presets from its channel inbox without a callback
	(`channelPickup`).
*/
#include <ofxgrip/core/CurveSetEditor.hpp>
#include <ofxgrip/core/WindowExtension.hpp>
#include <ofxgrip/ofx/Plugin.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace ofxgrip;

enum : ParameterId {
	kCurves = 100,
	kEdit = 101,
	kLiveUpdate = 102,
};

const std::vector<CurveChannel>& channels()
{
	static const std::vector<CurveChannel> list{{"luma", "Luma"}, {"red", "Red"}, {"green", "Green"}, {"blue", "Blue"}};
	return list;
}

EffectManifest makeManifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.test.curvesprobe";
	m.identity.uuid = "2D0F6B1C-94A7-4C35-9E0B-7A61D3C8F542";
	m.identity.name = "Curves Probe";
	m.identity.shortName = "Curves Probe";
	m.identity.grouping = "OfxGrip Tests";
	m.identity.description = "Applies curves edited in the plug-in's window.";
	m.version = Version{1, 1, 0};
	m.properties["channel"] = Value(true);
	m.properties["channelPickup"] = Value(true);
	m.capabilities.supportsTiles = true;
	m.capabilities.depths = {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float};
	m.parameters.push_back(ParameterSpec::buttonParam(kEdit, "edit", "Edit Curves"));
	m.parameters.push_back(ParameterSpec::boolParam(kLiveUpdate, "live", "Update while dragging", false));
	m.parameters.push_back(ParameterSpec::curvesParam(kCurves, "curves", "Curves", channels()));
	return m;
}

class CurvesProbe final : public Effect {
public:
	void loadExtensions(ExtensionSystem& system) override
	{
		window_ = static_cast<WindowExtension*>(system.load(std::make_unique<WindowExtension>()));
		window_->onClosed = [this] { note("window closed"); };
	}

	Error onCreate() override
	{
		note("created with " + std::to_string(stored().size()) + " curves");
		return Error::none();
	}

	Error onParameterClicked(ParameterId id) override
	{
		if (id != kEdit) {
			return Error::none();
		}
		if (editor_ == nullptr) {
			CurveEditorStyle style;
			style.readout = CurveReadout::FloatingChip;
			style.readoutTrigger = CurveReadoutTrigger::ActiveAndHover;
			editor_ = std::make_shared<CurveSetEditor>(channels(), style);
			editor_->onEdit = [this](const CurveSet& set) {
				if (Parameter* live = param(kLiveUpdate); live != nullptr && live->current().toBool(false)) {
					write(set, "drag");
				}
			};
			editor_->onCommit = [this](const CurveSet& set) { write(set, "commit"); };
			window_->setContentView(makeContentView(editor_, editor_->preferredSize()));
			note(std::string("content view ") + (window_->contentView() ? "made" : "missing"));
		}
		editor_->setCurves(stored());
		const WindowSize size = editor_->preferredSize();
		const Error e = window_->present(size, {size.width * 3, size.height * 2});
		note("present: " + e.describe());
		return Error::none();
	}

	/*! The host's undo, a reset, a paste, or a preset moves the open editor. */
	Error onInstanceChanged(const ChangeEvent& change) override
	{
		if (change.parameter == kCurves) {
			const CurveSet set = stored();
			note("host reports " + std::to_string(set.size()) + " curves, reason " + std::to_string(static_cast<int>(change.reason)));
			if (editor_ != nullptr && set != editor_->curves()) {
				editor_->setCurves(set);
			}
		}
		return Error::none();
	}

	Error render(RenderContext& context) override
	{
		if (context.outputIsGpu() || context.inputs.empty() || !context.inputs[0].connected) {
			return Error::make(ErrorCode::Unsupported, "The curves probe renders CPU frames of a connected source");
		}
		CurveSet set;
		static_cast<void>(CurveSet::fromText(context.snapshot.string(kCurves), set));
		std::array<std::vector<float>, 4> tables;
		for (std::size_t i = 0; i < tables.size(); ++i) {
			tables[i].resize(1024);
			const CurveChannel& channel = channels()[i];
			const CurveData* curve = set.curve(channel.key);
			(curve != nullptr ? *curve : CurveData::identity(channel.role, channel.domain)).buildLut(tables[i]);
		}
		const auto apply = [](const std::vector<float>& table, float value) {
			const float at = std::clamp(value, 0.0f, 1.0f) * static_cast<float>(table.size() - 1);
			const auto low = static_cast<std::size_t>(at);
			const std::size_t high = std::min(low + 1, table.size() - 1);
			return table[low] + (table[high] - table[low]) * (at - static_cast<float>(low));
		};
		const ImageView& in = context.inputs[0].view;
		const ImageView& out = context.output;
		const std::size_t components = componentCount(out.desc.components);
		return context.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					std::uint8_t* to = out.pixel(x, y);
					const std::uint8_t* from = in.pixel(x, y);
					if (to == nullptr) {
						continue;
					}
					for (std::size_t c = 0; c < components; ++c) {
						float value = from == nullptr ? 0.0f : readComponent(from, in.desc.depth, c);
						if (c < 3 && components >= 3) {
							value = apply(tables[c + 1], apply(tables[0], value));
						}
						writeComponent(to, out.desc.depth, c, value);
					}
				}
			}
		});
	}

private:
	CurveSet stored()
	{
		CurveSet set;
		if (Parameter* curves = param(kCurves)) {
			// `Value::toString` is for logs: it puts a string in quotes.
			const Value value = curves->current();
			static_cast<void>(CurveSet::fromText(value.is<std::string>() ? value.as<std::string>() : std::string(), set));
		}
		return set;
	}

	void write(const CurveSet& set, const char* why)
	{
		// The window's events arrive outside any host action.
		const EditScope scope = edit("Edit Curves");
		const Error e = param(kCurves)->setCurrent(Value(set.toText()));
		note(std::string("wrote ") + std::to_string(set.size()) + " curves (" + why + "): " + e.describe());
	}

	void note(const std::string& line) { services().log().info("curves probe: " + line); }

	WindowExtension* window_{nullptr};
	std::shared_ptr<CurveSetEditor> editor_;
};

void registerPlugins()
{
	PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<CurvesProbe>>(makeManifest()));
}

}  // namespace

OFXGRIP_BUNDLE(registerPlugins)
