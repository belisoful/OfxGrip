// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "BaselineSession.hpp"

#include "../TestEnvironment.hpp"

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/ofx/Descriptor.hpp>

#include "ofxParam.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <utility>

namespace ofxgrip::baseline {

using namespace minihost;

namespace {

constexpr int kBeforeEveryObserver = -1000;
constexpr int kAfterEveryObserver = 1000;

std::string statusName(OfxStatus status)
{
	switch (status) {
	case kOfxStatOK: return "OK";
	case kOfxStatFailed: return "Failed";
	case kOfxStatErrFatal: return "ErrFatal";
	case kOfxStatReplyDefault: return "ReplyDefault";
	default: return "status " + std::to_string(status);
	}
}

std::string framesText(const std::map<std::string, std::vector<FrameRange>>& frames)
{
	std::string out;
	for (const auto& [clip, ranges] : frames) {
		out += " " + clip + ":";
		for (const FrameRange& range : ranges) {
			out += number(range.first) + ".." + number(range.last) + ",";
		}
	}
	return out;
}

/*! The value of an instance parameter at frame 0, and its keys. */
std::string valueText(const Param& param)
{
	std::string out;
	const auto at = [&param](Time time) {
		if (param.isString()) {
			return quotedText(param.stringValueAt(time));
		}
		std::string text;
		for (double v : param.numericValueAt(time)) {
			text += (text.empty() ? "" : " ") + number(v);
		}
		return text;
	};
	if (param.keyCount() == 0) {
		return at(0);
	}
	for (Time time : param.keyTimes()) {
		out += (out.empty() ? "" : ", ") + number(time) + ": " + at(time);
	}
	return "keys {" + out + "}";
}

std::map<std::string, std::string> parameterLines(Param& param)
{
	std::map<std::string, std::string> props = propertyLines(param.props());
	if (param.name() == kInstanceStateParameterKey) {
		for (const std::string& line : stateLines(param.stringValueAt(0))) {
			const std::size_t space = line.find(' ', line.find(' ') + 1);
			props["value " + line.substr(0, space)] = space == std::string::npos ? "present" : line.substr(space + 1);
		}
	} else if (param.isString() || param.dimensions() > 0) {
		props["value"] = valueText(param);
	}
	return props;
}

ParameterState stateOf(const minihost::ParamSet& params)
{
	ParameterState out;
	for (const auto& param : params.params()) {
		out[param->name()] = parameterLines(*param);
	}
	return out;
}

std::string exactNumber(double value)
{
	char text[40];
	std::snprintf(text, sizeof text, "%.17g", value);
	return text;
}

std::string encodedText(const std::string& text)
{
	return base64Encode(Bytes(text.begin(), text.end()));
}

// One parameter of a project file: `text <base64>` or `numbers <v> ...`, and for an animated
// parameter one such group per key, each after `key <time>`.
std::string savedValue(const Param& param)
{
	const auto at = [&param](Time time) {
		if (param.isString()) {
			return "text " + encodedText(param.stringValueAt(time));
		}
		std::string out = "numbers";
		for (double v : param.numericValueAt(time)) {
			out += " " + exactNumber(v);
		}
		return out;
	};
	if (param.keyCount() == 0) {
		return at(0);
	}
	std::string out;
	for (Time time : param.keyTimes()) {
		out += (out.empty() ? "key " : " key ") + exactNumber(time) + " " + at(time);
	}
	return out;
}

void restoreValue(Param& param, const std::string& saved)
{
	std::istringstream in(saved);
	std::optional<Time> key;
	std::string kind;
	std::vector<double> numbers;
	std::string text;
	const auto finish = [&]() {
		if (kind == "text" && key) {
			param.setStringValueAt(*key, text);
		} else if (kind == "text") {
			param.setStringValue(text);
		} else if (kind == "numbers" && key) {
			param.setNumericValueAt(*key, numbers);
		} else if (kind == "numbers") {
			param.setNumericValue(numbers);
		}
		kind.clear();
		numbers.clear();
		text.clear();
	};
	for (std::string word; in >> word;) {
		if (word == "key") {
			finish();
			in >> word;
			key = std::strtod(word.c_str(), nullptr);
		} else if (word == "text" || word == "numbers") {
			kind = word;
		} else if (kind == "text") {
			Bytes bytes;
			EXPECT_TRUE(base64Decode(word, bytes)) << param.name();
			text.assign(bytes.begin(), bytes.end());
		} else {
			numbers.push_back(std::strtod(word.c_str(), nullptr));
		}
	}
	finish();
}

}  // namespace

// ---- Tap ----------------------------------------------------------------------------------------

Tap& Tap::shared()
{
	static Tap tap;
	return tap;
}

std::vector<Subscription> Tap::attach(EventBus& bus)
{
	std::vector<Subscription> out;
	for (std::size_t i = 0; i < static_cast<std::size_t>(EventId::Count); ++i) {
		const auto id = static_cast<EventId>(i);
		out.push_back(bus.subscribe(id, kBeforeEveryObserver, [this](Event& event) { see(event, true); }));
		out.push_back(bus.subscribe(id, kAfterEveryObserver, [this](Event& event) { see(event, false); }));
	}
	return out;
}

void Tap::note(const std::string& line)
{
	std::lock_guard<std::recursive_mutex> lock(mutex_);
	pullHostActions();
	lines_.push_back(line);
}

void Tap::setHost(MiniHost* host)
{
	std::lock_guard<std::recursive_mutex> lock(mutex_);
	host_ = host;
	lines_.clear();
}

void Tap::setKeys(std::map<ParameterId, std::string> keys)
{
	std::lock_guard<std::recursive_mutex> lock(mutex_);
	keys_ = std::move(keys);
}

std::vector<std::string> Tap::take()
{
	std::lock_guard<std::recursive_mutex> lock(mutex_);
	pullHostActions();
	return std::exchange(lines_, {});
}

void Tap::pullHostActions()
{
	if (host_ == nullptr) {
		return;
	}
	for (const std::string& action : host_->actionLog()) {
		lines_.push_back("host " + action);
	}
	host_->clearActionLog();
}

void Tap::see(const Event& event, bool first)
{
	std::lock_guard<std::recursive_mutex> lock(mutex_);
	pullHostActions();
	const std::string text = describe(event);
	if (!first && !lines_.empty() && lines_.back() == "> " + text) {
		lines_.back() = text;
		return;
	}
	lines_.push_back((first ? "> " : "< ") + text);
}

std::string Tap::keyOf(ParameterId id) const
{
	const auto found = keys_.find(id);
	return found != keys_.end() ? found->second : "#" + std::to_string(id);
}

std::string Tap::describe(const Event& event) const
{
	std::string out(toString(event.id));
	if (const auto* api = dynamic_cast<const ApiEvent*>(&event)) {
		out += " " + (api->spec != nullptr ? api->spec->key : keyOf(api->parameter));
		if (api->time != 0) {
			out += " @" + number(api->time);
		}
		if (!api->value.empty()) {
			out += api->parameter == kParameterIdInstanceState ? " (state)" : " " + formatted(api->value);
		}
		if (!api->label.empty()) {
			out += " label " + quotedText(api->label);
		}
		if (event.id == EventId::ApiGetFlags || event.id == EventId::ApiSetFlags || event.id == EventId::ApiSetFlagsPre) {
			out += " flags " + std::to_string(api->hostFlags.bits());
		}
		for (const ChoiceOption& option : api->options) {
			out += " option " + quotedText(option.key) + "/" + quotedText(option.label);
		}
		for (double v : api->minimum) {
			out += " min " + number(v);
		}
		for (double v : api->maximum) {
			out += " max " + number(v);
		}
		out += api->display ? " display" : "";
	} else if (const auto* change = dynamic_cast<const ChangeEvent*>(&event)) {
		out += " " + change->name + " reason " + std::to_string(static_cast<int>(change->reason)) + " @" + number(change->time);
	} else if (const auto* manifest = dynamic_cast<const ManifestEvent*>(&event)) {
		out += " " + std::to_string(manifest->parameters.size()) + " parameters";
	} else if (const auto* described = dynamic_cast<const DescribeEvent*>(&event)) {
		out += " " + std::string(toString(described->context));
	} else if (const auto* region = dynamic_cast<const RegionEvent*>(&event)) {
		out += " @" + number(region->time) + (region->handled ? " handled" : " default") + " " + formatted(region->regionOfDefinition);
		for (const auto& [clip, rect] : region->regions) {
			out += " " + clip + formatted(rect);
		}
	} else if (const auto* frames = dynamic_cast<const FramesEvent*>(&event)) {
		out += " @" + number(frames->time) + (frames->handled ? " handled" : " default") + framesText(frames->frames);
	} else if (const auto* identity = dynamic_cast<const IdentityEvent*>(&event)) {
		out += " @" + number(identity->time) + (identity->identity ? " identity " + identity->clip + " @" + number(identity->sourceTime) : std::string(" renders"));
	} else if (const auto* prefs = dynamic_cast<const ClipPreferencesEvent*>(&event)) {
		out += prefs->handled ? " handled" : " default";
	}
	if (event.result) {
		out += " result " + formatted(*event.result);
	}
	if (event.vetoed()) {
		out += " veto " + quotedText(event.error.message());
	}
	return out;
}

// ---- Session ------------------------------------------------------------------------------------

Session::Session(const BaselinePlugin& plugin, const std::string& profile, const HostOptions& options, Record& record)
: plugin_(plugin), profile_(profile), options_(options), record_(record)
{
	testing::setTestEnv("OFXGRIP_LANGUAGE", plugin.language.c_str());
	testing::setTestEnv("LC_ALL", "C");
	PluginRegistry::instance().clear();
}

Session::~Session()
{
	instance_.reset();
	host_.reset();
	Tap::shared().setHost(nullptr);
	describeTap_.clear();
	PluginRegistry::instance().clear();
}

Effect& Session::effect()
{
	return *static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
}

void Session::run()
{
	record_.beginProfile(profile_);
	describe();
	if (::testing::Test::HasFatalFailure()) {
		return;
	}
	create();
	if (::testing::Test::HasFatalFailure()) {
		return;
	}
	editEveryParameter();
	if (plugin_.steps) {
		plugin_.steps(*this);
	}
	geometry();
	renders();
	persist();
	step("destroy", [this](std::vector<std::string>&) { instance_.reset(); });
	openSavedProject();
	step("unload", [this](std::vector<std::string>& lines) { lines.push_back("unload " + statusName(host_->unload())); });
}

void Session::step(const std::string& title, const std::function<void(std::vector<std::string>&)>& work)
{
	const std::size_t messages = instance_ ? instance_->messages().size() : 0;
	std::vector<std::string> results;
	work(results);
	std::vector<std::string> lines = Tap::shared().take();
	lines.insert(lines.end(), results.begin(), results.end());
	if (instance_) {
		const std::vector<std::string> posted = instance_->messages();
		for (std::size_t i = messages; i < posted.size(); ++i) {
			lines.push_back("message " + quotedText(posted[i]));
		}
		const auto after = parameters();
		for (const auto& [name, props] : after) {
			for (const auto& [prop, value] : props) {
				const std::string& old = before_[name][prop];
				if (old != value) {
					lines.push_back("changed " + name + " " + prop + ": " + (old.empty() ? "none" : old) + " -> " + value);
				}
			}
		}
		before_ = after;
	}
	record_.section(title, std::move(lines));
}

std::map<std::string, std::string> Session::withoutMachineProperties(std::map<std::string, std::string> props) const
{
	if (plugin_.machineDecidesGpu) {
		for (const char* name : {kOfxImageEffectPropMetalRenderSupported, kOfxImageEffectPropOpenCLRenderSupported, kOfxImageEffectPropCudaRenderSupported, kOfxImageEffectPropCudaStreamSupported}) {
			if (props.count(name) != 0) {
				props[name] = "decided by the machine";
			}
		}
	}
	return props;
}

void Session::describe()
{
	std::unique_ptr<EffectFactory> factory = plugin_.make();
	EffectFactory* raw = factory.get();
	host_ = std::make_unique<MiniHost>(options_);
	Tap::shared().setHost(host_.get());
	Tap::shared().setKeys({});
	describeTap_ = Tap::shared().attach(raw->describeBus());
	index_ = PluginRegistry::instance().registerFactory(std::move(factory));
	ASSERT_GE(index_, 0);
	OfxPlugin* plugin = PluginRegistry::instance().plugin(index_);
	record_.section("plug-in", {std::string("identifier ") + plugin->pluginIdentifier, "version " + std::to_string(plugin->pluginVersionMajor) + "." + std::to_string(plugin->pluginVersionMinor),
	                            "slots " + std::to_string(PluginRegistry::instance().count())});
	OfxStatus status = kOfxStatFailed;
	step("load", [&](std::vector<std::string>& lines) {
		status = host_->load(plugin, baselineFolder() + "/Baseline.ofx.bundle");
		lines.push_back("load " + statusName(status));
	});
	ASSERT_EQ(status, kOfxStatOK);
	step("describe", [&](std::vector<std::string>& lines) {
		status = host_->describe();
		lines.push_back("describe " + statusName(status));
	});
	ASSERT_EQ(status, kOfxStatOK);
	std::vector<std::string> lines;
	for (const auto& [name, value] : withoutMachineProperties(propertyLines(*host_->descriptorProps()))) {
		lines.push_back(name + " " + value);
	}
	record_.section("descriptor", std::move(lines));
	for (const std::string& context : host_->describedContexts()) {
		const std::string prefix = context.substr(context.rfind("Context") + 7) + " ";
		for (const std::string& clip : host_->contextClips(context)) {
			std::vector<std::string> clipLines;
			for (const auto& [name, value] : propertyLines(*host_->contextClipProps(context, clip))) {
				clipLines.push_back(name + " " + value);
			}
			record_.section(prefix + "clip " + clip, std::move(clipLines));
		}
		std::vector<std::string> order;
		for (const auto& param : host_->contextParams(context)->params()) {
			order.push_back(param->name());
		}
		record_.section(prefix + "parameter order", std::move(order));
		for (const auto& param : host_->contextParams(context)->params()) {
			std::vector<std::string> paramLines{"type " + param->type()};
			for (const auto& [name, value] : propertyLines(param->props())) {
				paramLines.push_back(name + " " + value);
			}
			record_.section(prefix + "parameter " + param->name(), std::move(paramLines));
		}
	}
}

void Session::create()
{
	Project project;
	project.width = plugin_.width;
	project.height = plugin_.height;
	project.lastFrame = 4;
	step("create", [&](std::vector<std::string>&) { instance_ = host_->createInstance(plugin_.context, project, {}, [this](minihost::ParamSet& params) { before_ = stateOf(params); }); });
	ASSERT_NE(instance_, nullptr);
	std::map<ParameterId, std::string> keys;
	std::vector<std::string> ids;
	const auto name = [&](const ParameterSpec& spec) {
		keys[spec.id] = spec.key;
		ids.push_back(spec.key + " " + std::to_string(spec.id));
	};
	for (const ParameterSpec& spec : effect().manifest().flattenedParameters()) {
		name(spec);
	}
	for (const ParameterSpec& spec : frameworkParameters(effect().manifest(), true)) {
		name(spec);
	}
	Tap::shared().setKeys(std::move(keys));
	record_.section("parameter ids", std::move(ids));
	std::vector<std::string> extensions;
	for (const Extension* extension : effect().extensions().extensions()) {
		std::string line = extension->key();
		for (EventId id : extension->interests()) {
			line += " " + std::string(toString(id)) + ":" + std::to_string(extension->priority(id));
		}
		extensions.push_back(std::move(line));
	}
	record_.section("extensions", std::move(extensions));
	step("connect", [this](std::vector<std::string>& lines) {
		for (const std::string& clip : host_->contextClips(plugin_.context)) {
			if (clip == kOfxImageEffectOutputClipName) {
				continue;
			}
			instance_->setInput(clip, makeRampImage(plugin_.width, plugin_.height, BitDepth::Float));
			lines.push_back("clip changed " + clip + " " + statusName(instance_->clipChanged(clip)));
		}
	});
}

ParameterState Session::parameters()
{
	ParameterState out;
	for (const std::string& name : instance_->paramNames()) {
		out[name] = parameterLines(*instance_->param(name));
	}
	return out;
}

std::string Session::projectText()
{
	std::string out;
	for (const std::string& name : instance_->paramNames()) {
		Param* param = instance_->param(name);
		if ((param->isString() || param->dimensions() > 0) && param->props().getInt(kOfxParamPropPersistant, 1) != 0) {
			out += name + " " + savedValue(*param) + "\n";
		}
	}
	return out;
}

void Session::changeOf(const std::string& name)
{
	step("edit " + name, [&](std::vector<std::string>& lines) { lines.push_back("instance changed " + statusName(instance_->instanceChanged(name))); });
}

void Session::edit(const std::string& name, const std::vector<double>& value)
{
	instance_->setParam(name, value);
	changeOf(name);
}

void Session::edit(const std::string& name, const std::string& value)
{
	instance_->setStringParam(name, value);
	changeOf(name);
}

void Session::click(const std::string& name)
{
	changeOf(name);
}

void Session::editEveryParameter()
{
	for (const std::string& name : instance_->paramNames()) {
		Param* param = instance_->param(name);
		if (plugin_.unedited.count(name) != 0 || name.rfind("ofxgrip_", 0) == 0) {
			continue;
		}
		if (param->type() == kOfxParamTypePushButton) {
			click(name);
			continue;
		}
		if (param->isString()) {
			if (param->type() == kOfxParamTypeString) {
				edit(name, param->stringValueAt(0) + " edited");
			}
			continue;
		}
		if (param->dimensions() <= 0) {
			continue;
		}
		std::vector<double> value = param->numericValueAt(0);
		for (double& v : value) {
			if (param->type() == kOfxParamTypeBoolean) {
				v = v != 0 ? 0 : 1;
			} else if (param->type() == kOfxParamTypeChoice) {
				const int count = param->props().dimension(kOfxParamPropChoiceOption);
				v = count > 0 ? static_cast<double>((static_cast<int>(v) + 1) % count) : 0;
			} else {
				v += param->isInteger() ? 1 : 0.25;
			}
		}
		edit(name, value);
	}
}

void Session::geometry()
{
	step("geometry", [this](std::vector<std::string>& lines) {
		RectD region;
		const OfxStatus regionStatus = instance_->regionOfDefinition(1, {1, 1}, region);
		lines.push_back("region of definition " + statusName(regionStatus) + " " + formatted(region));
		std::map<std::string, std::vector<FrameRange>> frames;
		const OfxStatus framesStatus = instance_->framesNeeded(1, frames);
		lines.push_back("frames needed " + statusName(framesStatus) + framesText(frames));
		const OfxStatus preferencesStatus = instance_->clipPreferences();
		lines.push_back("clip preferences " + statusName(preferencesStatus) + (instance_->frameVarying() ? " frame varying" : ""));
		std::string clip;
		Time time = 0;
		const bool identity = instance_->isIdentity(1, {1, 1}, {0, 0, plugin_.width, plugin_.height}, clip, time);
		lines.push_back(identity ? "identity " + clip + " @" + number(time) : "not identity");
	});
}

void Session::render(const std::string& title, const RenderRequest& request)
{
	step("render " + title, [&](std::vector<std::string>& lines) {
		const RenderResult result = instance_->render(request);
		lines.push_back("render " + statusName(result.status) + " tiles " + std::to_string(result.tileCount) + (result.wasIdentity ? " identity " + result.identityClip + " @" + number(result.identityTime) : std::string()));
		for (OfxStatus status : result.tileStatuses) {
			if (status != kOfxStatOK) {
				lines.push_back("tile " + statusName(status));
			}
		}
		const std::vector<std::string> pixels = pixelLines(result.image);
		lines.insert(lines.end(), pixels.begin(), pixels.end());
	});
}

void Session::renders()
{
	RenderRequest whole;
	whole.time = 1;
	render("whole frame", whole);
	RenderRequest tiled = whole;
	tiled.tileSize = 8;
	render("tiled", tiled);
	RenderRequest half = whole;
	half.renderScale = {0.5, 0.5};
	render("half scale", half);
	for (BitDepth depth : plugin_.depths) {
		if (std::find(options_.depths.begin(), options_.depths.end(), ofxBitDepthName(depth)) == options_.depths.end()) {
			continue;
		}
		RenderRequest request = whole;
		request.depth = depth;
		render(std::string(toString(depth)), request);
	}
	step("render disconnected", [this](std::vector<std::string>& lines) {
		for (const std::string& clip : host_->contextClips(plugin_.context)) {
			if (clip != kOfxImageEffectOutputClipName) {
				instance_->disconnect(clip);
			}
		}
		RenderRequest request;
		const RenderResult result = instance_->render(request);
		lines.push_back("render " + statusName(result.status));
	});
}

void Session::persist()
{
	step("edit bracket", [this](std::vector<std::string>& lines) {
		lines.push_back("begin " + statusName(instance_->beginInstanceEdit()));
		lines.push_back("end " + statusName(instance_->endInstanceEdit()));
	});
	step("purge", [this](std::vector<std::string>& lines) { lines.push_back("purge " + statusName(instance_->purgeCaches())); });
	step("save", [this](std::vector<std::string>& lines) { lines.push_back("sync " + statusName(instance_->syncPrivateData())); });
	savedProject_ = projectText();
}

std::filesystem::path Session::projectFile() const
{
	return std::filesystem::path(baselineFolder()) / "projects" / (plugin_.name + "." + profile_ + ".txt");
}

void Session::openSavedProject()
{
	const std::filesystem::path file = projectFile();
	std::ifstream in(file, std::ios::binary);
	if (!in) {
		record_.section("open saved project", {"no project"});
		return;
	}
	std::map<std::string, std::string> saved;
	for (std::string line; std::getline(in, line);) {
		if (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		const std::size_t space = line.find(' ');
		saved[line.substr(0, space)] = space == std::string::npos ? std::string() : line.substr(space + 1);
	}
	Project project;
	project.width = plugin_.width;
	project.height = plugin_.height;
	project.lastFrame = 4;
	std::vector<std::string> missing;
	const auto restore = [&](minihost::ParamSet& params) {
		for (const auto& [name, value] : saved) {
			Param* param = params.find(name);
			if (param == nullptr) {
				missing.push_back("missing " + name);
			} else {
				restoreValue(*param, value);
			}
		}
		before_ = stateOf(params);
	};
	step("open saved project", [&](std::vector<std::string>& lines) {
		instance_ = host_->createInstance(plugin_.context, project, {}, restore);
		lines.insert(lines.end(), missing.begin(), missing.end());
	});
	ASSERT_NE(instance_, nullptr);
	RenderRequest request;
	request.time = 1;
	render("opened project", request);
	step("save opened project", [this](std::vector<std::string>& lines) { lines.push_back("sync " + statusName(instance_->syncPrivateData())); });
	step("close opened project", [this](std::vector<std::string>&) { instance_.reset(); });
}

}  // namespace ofxgrip::baseline
