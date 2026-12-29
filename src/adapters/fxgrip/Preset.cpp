// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/Preset.hpp>

#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/SharedFile.hpp>

#include <ofxgrip/core/Uuid.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <span>
#include <sstream>
#include <system_error>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

bool parseParameterId(const std::string& key, ParameterId& out)
{
	if (key.empty()) {
		return false;
	}
	char* end = nullptr;
	const unsigned long v = std::strtoul(key.c_str(), &end, 10);
	if (end == nullptr || *end != '\0') {
		return false;
	}
	out = static_cast<ParameterId>(v);
	return true;
}

PlistValue valuesToPlist(const std::map<ParameterId, Value>& values)
{
	PlistDict dict;
	for (const auto& [id, value] : values) {
		dict.emplace_back(std::to_string(id), plistFromValue(value));
	}
	return PlistValue(std::move(dict));
}

constexpr std::array<std::string_view, 6> kThumbnailExtensions{".png", ".jpg", ".jpeg", ".heic", ".tiff", ".tif"};
constexpr std::array<std::string_view, 3> kPreviewExtensions{".mov", ".mp4", ".m4v"};

/*! The existing file a relative path names inside a folder, or an empty path. */
std::filesystem::path fileInside(const std::filesystem::path& folder, const std::filesystem::path& relative)
{
	// Resolving a path with a root can reach another machine on Windows, so it is refused by its text.
	if (relative.empty() || relative.has_root_path()) {
		return {};
	}
	const std::filesystem::path inner = relative.lexically_normal();
	if (inner.empty() || *inner.begin() == "..") {
		return {};
	}
	std::error_code ec;
	const std::filesystem::path root = std::filesystem::canonical(folder, ec);
	if (ec) {
		return {};
	}
	const std::filesystem::path file = std::filesystem::canonical(root / inner, ec);
	if (ec || !std::filesystem::is_regular_file(file, ec)) {
		return {};
	}
	// A symbolic link may lead out of the folder.
	const auto [rootEnd, rest] = std::mismatch(root.begin(), root.end(), file.begin(), file.end());
	return rootEnd == root.end() && rest != file.end() ? file : std::filesystem::path();
}

std::filesystem::path mediaFile(const Preset& preset, const std::string& stated, std::span<const std::string_view> extensions)
{
	const std::filesystem::path folder = preset.mediaDirectory.empty() ? preset.path.parent_path() : preset.mediaDirectory;
	if (folder.empty()) {
		return {};
	}
	if (std::filesystem::path file = fileInside(folder, pathFromText(stated)); !file.empty()) {
		return file;
	}
	const std::string base = preset.path.empty() ? preset.name : pathText(preset.path.stem());
	if (base.empty()) {
		return {};
	}
	for (std::string_view extension : extensions) {
		if (std::filesystem::path file = fileInside(folder, pathFromText(base + std::string(extension))); !file.empty()) {
			return file;
		}
	}
	return {};
}

}  // namespace

std::filesystem::path Preset::thumbnailFile() const
{
	return mediaFile(*this, thumbnail, kThumbnailExtensions);
}

std::filesystem::path Preset::previewFile() const
{
	return mediaFile(*this, preview, kPreviewExtensions);
}

PlistValue Preset::toPlist() const
{
	PlistDict root;
	root.emplace_back(presetkeys::kFxFactoryCreatedByParameterId, PlistValue(static_cast<std::int64_t>(createdBy == kParameterIdNone ? 0 : createdBy)));
	root.emplace_back(presetkeys::kFxFactoryParameterValues, valuesToPlist(values));
	if (!pluginAuthor.empty()) {
		root.emplace_back(presetkeys::kFxFactoryPluginAuthor, PlistValue(pluginAuthor));
	}
	if (!pluginLocalizedNames.empty()) {
		PlistDict names;
		for (const auto& [language, text] : pluginLocalizedNames) {
			names.emplace_back(language, PlistValue(text));
		}
		root.emplace_back(presetkeys::kFxFactoryLocalizedName, PlistValue(std::move(names)));
	} else if (!pluginLocalizedName.empty()) {
		root.emplace_back(presetkeys::kFxFactoryLocalizedName, PlistValue(pluginLocalizedName));
	}
	if (!pluginUuid.empty()) {
		root.emplace_back(presetkeys::kFxFactoryPluginUuid, PlistValue(pluginUuid));
	}
	if (!pluginVersion.empty()) {
		root.emplace_back(presetkeys::kFxFactoryPluginVersion, PlistValue(pluginVersion));
	}
	if (!productId.empty()) {
		root.emplace_back(presetkeys::kFxFactoryProductId, PlistValue(productId));
	}
	if (!framework.empty()) {
		root.emplace_back(presetkeys::kFxGripFramework, PlistValue(framework));
	}
	if (!uuid.empty()) {
		root.emplace_back(presetkeys::kFxGripUuid, PlistValue(uuid));
	}
	if (!name.empty()) {
		root.emplace_back(presetkeys::kFxGripDisplayName, PlistValue(name));
	}
	if (!tag.empty()) {
		root.emplace_back(presetkeys::kFxGripTag, PlistValue(tag));
	}
	if (!createdTime.empty()) {
		root.emplace_back(presetkeys::kFxGripCreatedTime, PlistValue(createdTime));
	}
	if (!tags.empty()) {
		PlistDict byId;
		for (const auto& [id, list] : tags) {
			PlistArray array;
			for (const std::string& t : list) {
				array.emplace_back(t);
			}
			byId.emplace_back(std::to_string(id), PlistValue(std::move(array)));
		}
		root.emplace_back(presetkeys::kFxGripParameterTags, PlistValue(std::move(byId)));
	}
	if (!meta.empty()) {
		PlistDict byId;
		for (const auto& [id, entries] : meta) {
			PlistDict inner;
			for (const auto& [key, value] : entries) {
				inner.emplace_back(key, plistFromValue(value));
			}
			byId.emplace_back(std::to_string(id), PlistValue(std::move(inner)));
		}
		root.emplace_back(presetkeys::kFxGripParameterMeta, PlistValue(std::move(byId)));
	}
	if (!keyframes.empty()) {
		PlistDict byId;
		for (const auto& [id, keys] : keyframes) {
			PlistArray array;
			for (const PresetKeyframe& key : keys) {
				PlistDict entry;
				entry.emplace_back(presetkeys::kKeyframeTime, PlistValue(key.time));
				entry.emplace_back(presetkeys::kKeyframeValue, plistFromValue(key.value));
				array.emplace_back(std::move(entry));
			}
			byId.emplace_back(std::to_string(id), PlistValue(std::move(array)));
		}
		root.emplace_back(presetkeys::kFxGripParameterKeyframes, PlistValue(std::move(byId)));
	}
	if (frameRate > 0) {
		root.emplace_back(presetkeys::kFxGripFrameRate, PlistValue(frameRate));
	}
	for (const auto& [key, text] : {std::pair{presetkeys::kFxGripCategory, &category}, {presetkeys::kFxGripThumbnail, &thumbnail}, {presetkeys::kFxGripPreview, &preview}}) {
		if (!text->empty()) {
			root.emplace_back(key, PlistValue(*text));
		}
	}
	return PlistValue(std::move(root));
}

Error Preset::fromPlist(const PlistValue& plist, Preset& out)
{
	const PlistDict* root = plist.tryAs<PlistDict>();
	if (root == nullptr) {
		return Error::make(ErrorCode::Codec, "The preset is not a dictionary");
	}
	Preset p;
	if (const PlistValue* v = plist.get(presetkeys::kFxFactoryCreatedByParameterId)) {
		p.createdBy = static_cast<ParameterId>(v->toInteger(0));
	}
	if (const PlistValue* values = plist.get(presetkeys::kFxFactoryParameterValues)) {
		if (const PlistDict* dict = values->tryAs<PlistDict>()) {
			for (const auto& [key, node] : *dict) {
				ParameterId id = kParameterIdNone;
				Value value;
				if (parseParameterId(key, id) && valueFromPlist(node, value)) {
					p.values[id] = std::move(value);
				}
			}
		}
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxFactoryPluginAuthor)) {
		p.pluginAuthor = v->toString();
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxFactoryLocalizedName)) {
		if (const PlistDict* names = v->tryAs<PlistDict>()) {
			for (const auto& [language, text] : *names) {
				p.pluginLocalizedNames[language] = text.toString();
			}
			if (!p.pluginLocalizedNames.empty()) {
				auto english = p.pluginLocalizedNames.find("English");
				p.pluginLocalizedName = english != p.pluginLocalizedNames.end() ? english->second : p.pluginLocalizedNames.begin()->second;
			}
		} else {
			p.pluginLocalizedName = v->toString();
		}
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxFactoryPluginUuid)) {
		p.pluginUuid = v->toString();
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxFactoryPluginVersion)) {
		if (v->is<std::string>()) {
			p.pluginVersion = v->as<std::string>();
		} else if (v->kind() == PlistKind::Integer || v->kind() == PlistKind::Real) {
			p.pluginVersion = std::to_string(v->toInteger());
		}
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxFactoryProductId)) {
		p.productId = v->toString();
	}
	p.framework = "FxFactory";
	if (const PlistValue* v = plist.get(presetkeys::kFxGripFramework)) {
		p.framework = v->toString("FxGrip");
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxGripUuid)) {
		p.uuid = v->toString();
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxGripDisplayName)) {
		p.name = v->toString();
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxGripTag)) {
		p.tag = v->toString();
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxGripCreatedTime)) {
		p.createdTime = v->is<PlistDate>() ? v->as<PlistDate>().iso8601 : v->toString();
	}
	if (const PlistValue* tags = plist.get(presetkeys::kFxGripParameterTags)) {
		if (const PlistDict* dict = tags->tryAs<PlistDict>()) {
			for (const auto& [key, node] : *dict) {
				ParameterId id = kParameterIdNone;
				const PlistArray* list = node.tryAs<PlistArray>();
				if (!parseParameterId(key, id) || list == nullptr) {
					continue;
				}
				std::vector<std::string>& out_tags = p.tags[id];
				for (const PlistValue& t : *list) {
					if (t.is<std::string>()) {
						out_tags.push_back(t.as<std::string>());
					}
				}
			}
		}
	}
	if (const PlistValue* meta = plist.get(presetkeys::kFxGripParameterMeta)) {
		if (const PlistDict* dict = meta->tryAs<PlistDict>()) {
			for (const auto& [key, node] : *dict) {
				ParameterId id = kParameterIdNone;
				const PlistDict* entries = node.tryAs<PlistDict>();
				if (!parseParameterId(key, id) || entries == nullptr) {
					continue;
				}
				for (const auto& [name, value] : *entries) {
					Value v;
					if (valueFromPlist(value, v)) {
						p.meta[id][name] = std::move(v);
					}
				}
			}
		}
	}
	if (const PlistValue* keyframes = plist.get(presetkeys::kFxGripParameterKeyframes)) {
		if (const PlistDict* dict = keyframes->tryAs<PlistDict>()) {
			for (const auto& [key, node] : *dict) {
				ParameterId id = kParameterIdNone;
				const PlistArray* list = node.tryAs<PlistArray>();
				if (!parseParameterId(key, id) || list == nullptr) {
					continue;
				}
				std::vector<PresetKeyframe> keys;
				for (const PlistValue& entry : *list) {
					const PlistValue* time = entry.get(presetkeys::kKeyframeTime);
					const PlistValue* value = entry.get(presetkeys::kKeyframeValue);
					PresetKeyframe k;
					if (time == nullptr || value == nullptr || (time->kind() != PlistKind::Integer && time->kind() != PlistKind::Real) || !std::isfinite(time->toDouble()) || !valueFromPlist(*value, k.value)) {
						continue;
					}
					k.time = time->toDouble();
					keys.push_back(std::move(k));
				}
				std::stable_sort(keys.begin(), keys.end(), [](const PresetKeyframe& a, const PresetKeyframe& b) { return a.time < b.time; });
				if (!keys.empty()) {
					p.keyframes[id] = std::move(keys);
				}
			}
		}
	}
	if (const PlistValue* v = plist.get(presetkeys::kFxGripFrameRate)) {
		const double rate = v->toDouble();
		p.frameRate = std::isfinite(rate) && rate > 0 ? rate : 0;
	}
	for (const auto& [key, text] : {std::pair{presetkeys::kFxGripCategory, &p.category}, {presetkeys::kFxGripThumbnail, &p.thumbnail}, {presetkeys::kFxGripPreview, &p.preview}}) {
		if (const PlistValue* v = plist.get(key); v != nullptr && v->is<std::string>()) {
			*text = v->as<std::string>();
		}
	}
	out = std::move(p);
	return Error::none();
}

std::string Preset::serialize() const
{
	return writePlist(toPlist());
}

Error Preset::parse(std::string_view xml, Preset& out)
{
	PlistValue root;
	if (Error e = parsePlist(xml, root)) {
		return e;
	}
	return fromPlist(root, out);
}

Error Preset::load(const std::filesystem::path& file, Preset& out)
{
	std::ifstream in(file, std::ios::binary);
	if (!in) {
		return Error::make(ErrorCode::NotFound, "The preset file cannot be read").with("path", pathText(file));
	}
	std::stringstream buffer;
	buffer << in.rdbuf();
	Preset p;
	if (Error e = parse(buffer.str(), p)) {
		return e.with("path", pathText(file));
	}
	p.source = PresetSource::File;
	p.path = file;
	if (p.name.empty()) {
		p.name = pathText(file.stem());
	}
	out = std::move(p);
	return Error::none();
}

Error Preset::save(const std::filesystem::path& file) const
{
	std::error_code ec;
	std::filesystem::create_directories(file.parent_path(), ec);
	if (writeSharedFile(file, serialize())) {
		return Error::make(ErrorCode::Failed, "The preset file cannot be written").with("path", pathText(file));
	}
	return Error::none();
}

std::string Preset::makeUuid()
{
	return ofxgrip::makeUuid();
}

std::string Preset::nowIso8601()
{
	const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
	std::tm utc{};
#if defined(_WIN32)
	gmtime_s(&utc, &now);
#else
	gmtime_r(&now, &utc);
#endif
	char buffer[32];
	std::strftime(buffer, sizeof buffer, "%Y-%m-%dT%H:%M:%SZ", &utc);
	return buffer;
}

std::string Preset::fileNameFor(std::string_view displayName)
{
	std::string out = safeFileName(displayName);
	if (out.empty()) {
		out = "Preset";
	}
	return out + presetkeys::kExtension;
}

OFXGRIP_FXGRIP_NAMESPACE_END
