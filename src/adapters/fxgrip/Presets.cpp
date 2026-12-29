// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/Presets.hpp>

#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/adapters/fxgrip/MetaExtension.hpp>

#include <algorithm>
#include <cmath>
#include <set>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

// ---- helpers ------------------------------------------------------------------------------------

Preset resolveManifestPreset(const EffectManifest& manifest, const ManifestPreset& source)
{
	Preset out;
	out.name = source.name;
	out.tag = source.tag;
	out.framework = "OfxGrip";
	out.source = PresetSource::Manifest;
	out.pluginUuid = manifest.identity.uuid;
	out.pluginVersion = manifest.version.toString();
	out.pluginAuthor = manifest.identity.author;
	out.pluginLocalizedName = manifest.identity.name;
	out.productId = manifest.identity.productId;
	for (const auto& [key, value] : source.values) {
		if (const ParameterSpec* spec = manifest.find(key)) {
			out.values[spec->id] = value;
		}
	}
	for (const auto& [key, list] : source.tags) {
		if (const ParameterSpec* spec = manifest.find(key)) {
			out.tags[spec->id] = list;
		}
	}
	for (const auto& [key, entries] : source.meta) {
		if (const ParameterSpec* spec = manifest.find(key)) {
			out.meta[spec->id] = entries;
		}
	}
	out.category = source.category;
	out.thumbnail = source.thumbnail;
	out.preview = source.preview;
	return out;
}

bool coercePresetValue(const ParameterSpec& spec, const Value& in, Value& out)
{
	switch (spec.type) {
	case ParameterType::Menu:
	case ParameterType::Presets: {
		if (const std::string* key = in.tryAs<std::string>()) {
			const int index = spec.optionIndex(*key);
			if (index < 0) {
				return false;
			}
			out = Value(index);
			return true;
		}
		if (in.kind() == ValueKind::Int || in.kind() == ValueKind::Double || in.kind() == ValueKind::Bool) {
			out = Value(in.toInt(0));
			return true;
		}
		return false;
	}
	case ParameterType::Toggle:
	case ParameterType::Switch:
		if (in.kind() == ValueKind::Int || in.kind() == ValueKind::Double || in.kind() == ValueKind::Bool || in.kind() == ValueKind::String) {
			out = Value(in.toBool(false));
			return true;
		}
		return false;
	case ParameterType::Int:
	case ParameterType::Random:
		if (in.kind() == ValueKind::Int || in.kind() == ValueKind::Double || in.kind() == ValueKind::Bool) {
			out = Value(in.toInt(0));
			return true;
		}
		return false;
	case ParameterType::Float:
	case ParameterType::Angle:
	case ParameterType::Percent:
	case ParameterType::Progress:
	case ParameterType::TrackingOpacity:
		if (in.kind() == ValueKind::Int || in.kind() == ValueKind::Double || in.kind() == ValueKind::Bool) {
			out = Value(in.toDouble(0.0));
			return true;
		}
		return false;
	case ParameterType::Point:
		if (const Point2D* p = in.tryAs<Point2D>()) {
			out = Value(*p);
			return true;
		}
		if (const Point3D* p = in.tryAs<Point3D>()) {
			out = Value(Point2D{p->x, p->y});
			return true;
		}
		return false;
	case ParameterType::Point3D:
		if (const Point3D* p = in.tryAs<Point3D>()) {
			out = Value(*p);
			return true;
		}
		if (const Point2D* p = in.tryAs<Point2D>()) {
			out = Value(Point3D{p->x, p->y, 0.0});
			return true;
		}
		return false;
	case ParameterType::RGB:
		if (const RGB* c = in.tryAs<RGB>()) {
			out = Value(*c);
			return true;
		}
		if (const RGBA* c = in.tryAs<RGBA>()) {
			out = Value(RGB{c->r, c->g, c->b});
			return true;
		}
		return false;
	case ParameterType::RGBA:
		if (const RGBA* c = in.tryAs<RGBA>()) {
			out = Value(*c);
			return true;
		}
		if (const RGB* c = in.tryAs<RGB>()) {
			out = Value(RGBA{c->r, c->g, c->b, 1.0});
			return true;
		}
		return false;
	case ParameterType::String:
	case ParameterType::FontMenu:
	case ParameterType::PathID:
	case ParameterType::Gradient:
	case ParameterType::Curves:
	case ParameterType::Histogram:
	case ParameterType::ObjectTracker:
	case ParameterType::Banner:
	case ParameterType::Status:
	case ParameterType::Capsule:
	case ParameterType::Divider:
		if (in.kind() == ValueKind::Blob || in.kind() == ValueKind::Empty) {
			return false;
		}
		out = in.is<std::string>() ? in : Value(in.toString());
		return true;
	case ParameterType::Custom:
	case ParameterType::Blob:
		if (in.kind() == ValueKind::Blob || in.kind() == ValueKind::String) {
			out = in;
			return true;
		}
		return false;
	default:
		return false;
	}
}

std::filesystem::path bundleDirectoryFor(const std::filesystem::path& reported)
{
	if (reported.empty()) {
		return {};
	}
	for (std::filesystem::path p = reported; !p.empty() && p != p.root_path(); p = p.parent_path()) {
		if (p.extension() == ".bundle") {
			return p;
		}
		if (p.parent_path() == p) {
			break;
		}
	}
	std::error_code ec;
	if (std::filesystem::is_directory(reported, ec)) {
		return reported;
	}
	return reported.parent_path();
}

std::vector<Preset> presetsInDirectory(const std::filesystem::path& directory, std::string_view tag, PresetSource source)
{
	std::vector<Preset> out;
	std::error_code ec;
	if (directory.empty() || !std::filesystem::is_directory(directory, ec)) {
		return out;
	}
	for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
		if (!entry.is_regular_file(ec) || entry.path().extension() != presetkeys::kExtension) {
			continue;
		}
		Preset preset;
		if (!Preset::load(entry.path(), preset).ok()) {
			continue;
		}
		preset.source = source;
		if (preset.tag.empty()) {
			preset.tag = std::string(tag);
		}
		out.push_back(std::move(preset));
	}
	std::sort(out.begin(), out.end(), [](const Preset& a, const Preset& b) { return a.name < b.name; });
	return out;
}

std::vector<PresetMenuEntry> presetMenuEntries(const std::vector<Preset>& user, const std::vector<Preset>& plugin, bool browse)
{
	std::vector<PresetMenuEntry> out;
	out.push_back({PresetMenuEntry::Kind::Default, "Default", ""});
	auto section = [&out](const std::vector<Preset>& list, PresetMenuEntry::Kind kind) {
		if (list.empty()) {
			return;
		}
		out.push_back({PresetMenuEntry::Kind::Separator, "\xE2\x94\x80\xE2\x94\x80\xE2\x94\x80\xE2\x94\x80", ""});
		for (const Preset& preset : list) {
			out.push_back({kind, preset.name, preset.name});
		}
	};
	section(user, PresetMenuEntry::Kind::User);
	section(plugin, PresetMenuEntry::Kind::Plugin);
	out.push_back({PresetMenuEntry::Kind::Separator, "\xE2\x94\x80\xE2\x94\x80\xE2\x94\x80\xE2\x94\x80", ""});
	if (browse) {
		out.push_back({PresetMenuEntry::Kind::Browse, "Browse Presets...", ""});
	}
	out.push_back({PresetMenuEntry::Kind::Reveal, "Reveal User Presets...", ""});
	out.push_back({PresetMenuEntry::Kind::Save, "Save Preset", ""});
	return out;
}

std::vector<ChoiceOption> presetMenuOptions(const std::vector<PresetMenuEntry>& entries)
{
	std::vector<ChoiceOption> out;
	int separators = 0;
	for (const PresetMenuEntry& entry : entries) {
		std::string key;
		switch (entry.kind) {
		case PresetMenuEntry::Kind::Default: key = "default"; break;
		case PresetMenuEntry::Kind::Separator: key = "separator" + std::to_string(++separators); break;
		case PresetMenuEntry::Kind::User: key = "user:" + entry.name; break;
		case PresetMenuEntry::Kind::Plugin: key = "plugin:" + entry.name; break;
		case PresetMenuEntry::Kind::Reveal: key = "reveal"; break;
		case PresetMenuEntry::Kind::Save: key = "save"; break;
		case PresetMenuEntry::Kind::Browse: key = "browse"; break;
		}
		out.push_back({key, entry.label});
	}
	return out;
}

std::vector<PresetMenuEntry> presetMenuEntriesForTag(const EffectManifest& manifest, const std::filesystem::path& bundlePath, const std::filesystem::path& userSupportDirectory, std::string_view tag, bool browse)
{
	std::vector<Preset> plugin;
	for (const ManifestPreset& preset : manifest.presets) {
		if (preset.tag == tag) {
			plugin.push_back(resolveManifestPreset(manifest, preset));
		}
	}
	if (!bundlePath.empty() && !tag.empty()) {
		const std::vector<Preset> bundled = presetsInDirectory(bundleDirectoryFor(bundlePath) / "Contents" / "Resources" / "Presets" / pathFromText(tag), tag, PresetSource::Bundle);
		plugin.insert(plugin.end(), bundled.begin(), bundled.end());
	}
	std::vector<Preset> user;
	if (!userSupportDirectory.empty() && !tag.empty()) {
		user = presetsInDirectory(userSupportDirectory / "Presets" / pathFromText(tag), tag, PresetSource::User);
	}
	return presetMenuEntries(user, plugin, browse);
}

bool showsPresetBrowser(const ParameterSpec& control)
{
	const auto entry = control.meta.find(kPresetBrowserMeta);
	return control.type == ParameterType::Presets && entry != control.meta.end() && entry->second.toBool(false);
}

std::vector<TileSection> presetBrowserSections(const std::vector<Preset>& user, const std::vector<Preset>& plugin)
{
	std::vector<TileSection> out;
	std::size_t id = 0;
	const auto add = [&](TileSection& section, const Preset& preset) { section.items.push_back({id, preset.name, preset.category, preset.thumbnailFile(), preset.previewFile()}); };
	TileSection mine{std::string(kPresetBrowserUserSection), {}};
	for (const Preset& preset : user) {
		if (!preset.name.empty()) {
			add(mine, preset);
		}
		++id;
	}
	if (!mine.items.empty()) {
		out.push_back(std::move(mine));
	}
	const auto firstPlugin = static_cast<std::ptrdiff_t>(out.size());
	for (const Preset& preset : plugin) {
		if (!preset.name.empty()) {
			const std::string_view title = preset.category.empty() ? kPresetBrowserBuiltInSection : std::string_view(preset.category);
			auto section = std::find_if(out.begin() + firstPlugin, out.end(), [&](const TileSection& s) { return s.title == title; });
			if (section == out.end()) {
				section = out.insert(out.end(), TileSection{std::string(title), {}});
			}
			add(*section, preset);
		}
		++id;
	}
	return out;
}

// ---- PresetManager ------------------------------------------------------------------------------

namespace {

/*! What the numbers of a preset file count, by the framework that wrote it. */
struct PresetUnits {
	std::string_view framework;
	Point2D projectSize;
	Point2D projectOffset;
	double pixelAspect{1};

	/*! A value of a file in this adapter's terms: canonical coordinates, and angles in degrees. */
	Value toModel(const ParameterSpec& spec, const Value& value) const
	{
		// FxPlug hands a plug-in fractions of the image and radians, and FxGrip and FxFactory store those.
		const bool fxPlug = framework == "FxGrip" || framework == "FxFactory";
		if (fxPlug && spec.type == ParameterType::Angle && (value.is<double>() || value.is<int>())) {
			return Value(value.toDouble() * 57.295779513082320877);
		}
		if (spec.type != ParameterType::Point && spec.type != ParameterType::Point3D) {
			return value;
		}
		Point2D scale{1, 1};
		Point2D origin;
		if (fxPlug && projectSize.x > 0 && projectSize.y > 0) {
			scale = projectSize;
			origin = projectOffset;
		} else if (framework == "AEGrip" && pixelAspect > 0) {
			// AEGrip counts the pixels of the layer.
			scale.x = pixelAspect;
		}
		if (const Point2D* point = value.tryAs<Point2D>()) {
			return Value(Point2D{point->x * scale.x + origin.x, point->y * scale.y + origin.y});
		}
		if (const Point3D* point = value.tryAs<Point3D>()) {
			return Value(Point3D{point->x * scale.x + origin.x, point->y * scale.y + origin.y, point->z * scale.y});
		}
		return value;
	}
};

}  // namespace

PresetManager::PresetManager(EffectHost& host, MetaManager* meta) : host_(host), meta_(meta) {}

Preset PresetManager::capture(std::string_view name, std::string_view tag, const PresetCaptureOptions& options) const
{
	const EffectManifest& manifest = host_.manifest();
	ParameterService& params = host_.services().parameters();
	Preset out;
	out.name = std::string(name);
	out.tag = std::string(tag);
	out.framework = "OfxGrip";
	out.uuid = Preset::makeUuid();
	out.createdTime = Preset::nowIso8601();
	out.pluginUuid = manifest.identity.uuid;
	out.pluginVersion = manifest.version.toString();
	out.pluginAuthor = manifest.identity.author;
	out.pluginLocalizedName = manifest.identity.name;
	out.productId = manifest.identity.productId;
	for (ParameterId id : params.ids()) {
		const ParameterSpec* spec = params.spec(id);
		if (spec == nullptr || !spec->hasState() || spec->type == ParameterType::Presets || isReservedParameterId(id)) {
			continue;
		}
		if (!spec->appFlags.has(AppFlag::PresetNoValue)) {
			Value value;
			if ((options.time ? params.get(id, *options.time, value) : params.getCurrent(id, value)).ok()) {
				out.values[id] = std::move(value);
				if (options.keyframes) {
					captureKeyframes(id, out);
				}
			}
		}
		if (!spec->appFlags.has(AppFlag::PresetNoTags)) {
			const std::vector<std::string> tags = meta_ != nullptr && meta_->has(id) ? meta_->tags(id) : spec->tags;
			if (!tags.empty()) {
				out.tags[id] = tags;
			}
		}
		if (!spec->appFlags.has(AppFlag::PresetNoMeta)) {
			std::map<std::string, Value> entries = meta_ != nullptr && meta_->has(id) ? meta_->metaOf(id) : spec->meta;
			entries.erase(std::string(MetaManager::kSelectedPresetKey));
			if (!entries.empty()) {
				out.meta[id] = std::move(entries);
			}
		}
	}
	return out;
}

void PresetManager::captureKeyframes(ParameterId id, Preset& out) const
{
	ParameterService& params = host_.services().parameters();
	int count = 0;
	if (!params.keyframeCount(id, count).ok() || count <= 0) {
		return;
	}
	TimeService& time = host_.services().time();
	const Time start = time.timeBounds().first;
	std::vector<PresetKeyframe> keys;
	for (int index = 0; index < count; ++index) {
		PresetKeyframe key;
		Time at = 0;
		if (!params.keyframeTime(id, index, at).ok() || !params.get(id, at, key.value).ok()) {
			continue;
		}
		key.time = at - start;
		keys.push_back(std::move(key));
	}
	if (keys.empty()) {
		return;
	}
	std::stable_sort(keys.begin(), keys.end(), [](const PresetKeyframe& a, const PresetKeyframe& b) { return a.time < b.time; });
	out.keyframes[id] = std::move(keys);
	const double rate = time.frameRate();
	out.frameRate = rate > 0 ? rate : 0;
}

bool PresetManager::compatible(const Preset& preset) const
{
	if (preset.pluginUuid.empty()) {
		return true;
	}
	const EffectManifest& manifest = host_.manifest();
	if (preset.pluginUuid == manifest.identity.uuid) {
		return true;
	}
	return std::find(manifest.priorUuids.begin(), manifest.priorUuids.end(), preset.pluginUuid) != manifest.priorUuids.end();
}

Error PresetManager::apply(const Preset& preset, const PresetApplyOptions& options, std::optional<Time> time)
{
	if (!options.ignoreCompatibility && !compatible(preset)) {
		return Error::make(ErrorCode::Unsupported, "The preset was made for another plug-in").with("presetPlugin", preset.pluginUuid);
	}
	ParameterService& params = host_.services().parameters();
	Error first;
	auto note = [&first](Error e) {
		if (e && first.ok()) {
			first = std::move(e);
		}
	};
	auto inBoundary = [&](ParameterId id, const ParameterSpec& spec) {
		if (options.ignoreTagBoundary || preset.tag.empty()) {
			return true;
		}
		const std::vector<std::string> tags = meta_ != nullptr && meta_->has(id) ? meta_->tags(id) : spec.tags;
		return std::find(tags.begin(), tags.end(), preset.tag) != tags.end();
	};
	auto writable = [&](ParameterId id) -> const ParameterSpec* {
		const ParameterSpec* spec = params.spec(id);
		if (spec == nullptr || id == preset.createdBy || spec->type == ParameterType::Presets || !inBoundary(id, *spec)) {
			return nullptr;
		}
		return spec;
	};
	TimeService& project = host_.services().time();
	const PresetUnits units{preset.framework, project.projectSize(), project.projectOffset(), project.projectPixelAspect()};
	auto convert = [&](const ParameterSpec& spec, const Value& value, Value& out) {
		Value source = units.toModel(spec, value);
		if (options.remap) {
			if (std::optional<Value> remapped = options.remap(spec, source)) {
				source = std::move(*remapped);
			}
		}
		return coercePresetValue(spec, source, out);
	};
	std::set<ParameterId> keyed;
	if (!options.ignoreKeyframes) {
		TimeService& clock = host_.services().time();
		const Time start = clock.timeBounds().first;
		const double rate = clock.frameRate();
		const bool rescale = preset.frameRate > 0 && rate > 0 && preset.frameRate != rate;
		for (const auto& [id, keys] : preset.keyframes) {
			const ParameterSpec* spec = writable(id);
			if (spec == nullptr || spec->hostFlags.has(HostFlag::NotAnimatable)) {
				continue;
			}
			std::vector<std::pair<Time, Value>> writes;
			for (const PresetKeyframe& key : keys) {
				Value coerced;
				if (convert(*spec, key.value, coerced)) {
					const Time offset = rescale ? std::round(key.time * rate / preset.frameRate) : key.time;
					writes.emplace_back(start + offset, std::move(coerced));
				}
			}
			if (writes.empty()) {
				continue;
			}
			keyed.insert(id);
			if (Error e = params.deleteAllKeyframes(id)) {
				note(std::move(e));
				continue;
			}
			for (const auto& [at, value] : writes) {
				note(params.set(id, at, value));
			}
		}
	}
	for (const auto& [id, value] : preset.values) {
		const ParameterSpec* spec = writable(id);
		if (spec == nullptr || keyed.count(id) != 0) {
			continue;
		}
		Value coerced;
		if (!convert(*spec, value, coerced)) {
			continue;
		}
		note(time ? params.set(id, *time, coerced) : params.setCurrent(id, coerced));
	}
	if (meta_ != nullptr && !options.ignoreTags) {
		for (const auto& [id, tags] : preset.tags) {
			const ParameterSpec* spec = params.spec(id);
			if (spec == nullptr || spec->appFlags.has(AppFlag::PresetNoTags) || !inBoundary(id, *spec)) {
				continue;
			}
			meta_->setTags(id, tags);
		}
	}
	if (meta_ != nullptr && !options.ignoreMeta) {
		for (const auto& [id, entries] : preset.meta) {
			const ParameterSpec* spec = params.spec(id);
			if (spec == nullptr || spec->appFlags.has(AppFlag::PresetNoMeta) || !inBoundary(id, *spec)) {
				continue;
			}
			for (const auto& [key, value] : entries) {
				meta_->setMeta(id, key, value);
			}
		}
	}
	return first;
}

std::vector<Preset> PresetManager::manifestPresets(std::string_view tag) const
{
	std::vector<Preset> out;
	for (const ManifestPreset& preset : host_.manifest().presets) {
		if (preset.tag == tag) {
			out.push_back(resolveManifestPreset(host_.manifest(), preset));
			out.back().mediaDirectory = bundlePresetDirectory(tag);
		}
	}
	return out;
}

std::filesystem::path PresetManager::bundlePresetDirectory(std::string_view tag) const
{
	const std::filesystem::path bundle = bundleDirectoryFor(host_.services().identity().bundlePath);
	if (bundle.empty() || tag.empty()) {
		return {};
	}
	return bundle / "Contents" / "Resources" / "Presets" / pathFromText(tag);
}

std::filesystem::path PresetManager::userPresetDirectory(std::string_view tag) const
{
	if (tag.empty()) {
		return {};
	}
	return host_.services().paths().userSupportDirectory() / "Presets" / pathFromText(tag);
}

std::vector<Preset> PresetManager::bundlePresets(std::string_view tag) const
{
	return presetsInDirectory(bundlePresetDirectory(tag), tag, PresetSource::Bundle);
}

std::vector<Preset> PresetManager::pluginPresets(std::string_view tag) const
{
	std::vector<Preset> out = manifestPresets(tag);
	const std::vector<Preset> bundled = bundlePresets(tag);
	out.insert(out.end(), bundled.begin(), bundled.end());
	return out;
}

std::vector<Preset> PresetManager::userPresets(std::string_view tag) const
{
	return presetsInDirectory(userPresetDirectory(tag), tag, PresetSource::User);
}

std::vector<Preset> PresetManager::presetsForTag(std::string_view tag) const
{
	std::vector<Preset> out = pluginPresets(tag);
	const std::vector<Preset> user = userPresets(tag);
	out.insert(out.end(), user.begin(), user.end());
	return out;
}

std::optional<Preset> PresetManager::find(std::string_view tag, std::string_view name) const
{
	for (const Preset& preset : userPresets(tag)) {
		if (preset.name == name) {
			return preset;
		}
	}
	for (const Preset& preset : pluginPresets(tag)) {
		if (preset.name == name) {
			return preset;
		}
	}
	return std::nullopt;
}

std::vector<PresetMenuEntry> PresetManager::menuEntries(std::string_view tag, bool browse) const
{
	return presetMenuEntries(userPresets(tag), pluginPresets(tag), browse);
}

Error PresetManager::saveUserPreset(Preset& preset) const
{
	const std::filesystem::path dir = userPresetDirectory(preset.tag);
	if (dir.empty()) {
		return Error::make(ErrorCode::Value, "A user preset needs a tag").with("preset", preset.name);
	}
	const std::filesystem::path file = dir / pathFromText(Preset::fileNameFor(preset.name));
	if (Error e = preset.save(file)) {
		return e;
	}
	preset.path = file;
	preset.source = PresetSource::User;
	return Error::none();
}

std::unique_ptr<FolderWatch> PresetManager::watchUserPresets(std::string_view tag, std::function<void()> handler) const
{
	const std::filesystem::path dir = userPresetDirectory(tag);
	return dir.empty() ? nullptr : watchFolder(dir, std::move(handler));
}

namespace {

/*! The row of a recorded selection name, or -1. */
int rowOfSelection(const std::vector<PresetMenuEntry>& list, std::string_view name)
{
	for (std::size_t i = 0; i < list.size(); ++i) {
		const bool named = list[i].kind == PresetMenuEntry::Kind::User || list[i].kind == PresetMenuEntry::Kind::Plugin;
		if (named ? list[i].name == name : (list[i].kind == PresetMenuEntry::Kind::Default && name == "Default")) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

}  // namespace

// ---- PresetsExtension ---------------------------------------------------------------------------

/*! The browser's window on an effect without a `WindowExtension`. */
class PresetsExtension::OwnWindow final : public InstanceWindow {
public:
	explicit OwnWindow(std::string name) : name_(std::move(name)) {}

private:
	std::string effectName() const override { return name_; }
	std::string name_;
};

PresetsExtension::PresetsExtension(MetaManager* meta) : meta_(meta), link_(std::make_shared<Link>())
{
	link_->extension = this;
}

PresetsExtension::~PresetsExtension()
{
	link_->extension = nullptr;
	dropBrowser();
}

std::vector<EventId> PresetsExtension::interests() const
{
	return {EventId::CreateInstance, EventId::InstanceChanged, EventId::DestroyInstance};
}

int PresetsExtension::priority(EventId id) const
{
	switch (id) {
	case EventId::CreateInstance:
		return kPriorityFrameworkReconstruct + 1;
	case EventId::InstanceChanged:
		return MetaExtension::kPriorityTargetPresets - 2;
	default:
		return defaultPriority();
	}
}

bool PresetsExtension::load(EffectHost& host, int index)
{
	if (!Extension::load(host, index)) {
		return false;
	}
	ParameterService& params = host.services().parameters();
	for (ParameterId id : params.ids()) {
		const ParameterSpec* spec = params.spec(id);
		if (spec == nullptr || spec->type != ParameterType::Presets) {
			continue;
		}
		controls_.push_back(id);
		tags_[id] = spec->tags.empty() ? std::string() : spec->tags.front();
		lastIndex_[id] = 0;
	}
	manager_ = std::make_unique<PresetManager>(host, meta_);
	watchUserFolders();
	return true;
}

void PresetsExtension::watchUserFolders()
{
	for (const auto& [control, tag] : tags_) {
		if (watches_.count(tag) != 0) {
			continue;
		}
		if (std::unique_ptr<FolderWatch> watch = manager_->watchUserPresets(tag, [this]() {
			    stale_ = true;
			    withBrowser(&PresetsExtension::reloadBrowser);
		    })) {
			watches_[tag] = std::move(watch);
		}
	}
}

std::vector<PresetMenuEntry> PresetsExtension::shownEntries(ParameterId control) const
{
	auto it = shown_.find(control);
	return it == shown_.end() ? entries(control) : it->second;
}

void PresetsExtension::refreshMenus()
{
	HostServices& services = host()->services();
	ParameterService& params = services.parameters();
	if (services.profile().has(Quirk::NoDynamicChoices) || services.profile().has(Quirk::ChoiceOptionsFrozenAfterDescribe) || !params.canWrite()) {
		return;
	}
	stale_ = false;
	for (ParameterId control : controls_) {
		std::vector<PresetMenuEntry> list = entries(control);
		if (list == shownEntries(control)) {
			continue;
		}
		if (!params.setOptions(control, presetMenuOptions(list)).ok()) {
			continue;
		}
		// The host keeps the index, so the recorded name moves the selection to its new row.
		const int row = std::max(0, rowOfSelection(list, selectedName(control)));
		params.setCurrent(control, Value(row));
		lastIndex_[control] = row;
		shown_[control] = std::move(list);
	}
}

void PresetsExtension::handle(Event& event)
{
	switch (event.id) {
	case EventId::CreateInstance:
		restoreSelections();
		break;
	case EventId::InstanceChanged:
		onChange(static_cast<const ChangeEvent&>(event));
		// The change's index refers to the menu the host showed, so the menus are rebuilt after it.
		if (stale_.load()) {
			refreshMenus();
		}
		break;
	case EventId::DestroyInstance:
		link_->extension = nullptr;
		dropBrowser();
		break;
	default:
		break;
	}
}

std::vector<PresetMenuEntry> PresetsExtension::entries(ParameterId control) const
{
	auto it = tags_.find(control);
	if (it == tags_.end()) {
		return {};
	}
	const ParameterSpec* spec = host()->services().parameters().spec(control);
	return manager_->menuEntries(it->second, spec != nullptr && showsPresetBrowser(*spec));
}

std::string PresetsExtension::tagOf(ParameterId control) const
{
	auto it = tags_.find(control);
	return it == tags_.end() ? std::string() : it->second;
}

std::string PresetsExtension::selectedName(ParameterId control) const
{
	if (meta_ == nullptr) {
		return {};
	}
	std::optional<Value> v = meta_->meta(control, MetaManager::kSelectedPresetKey);
	return v && v->is<std::string>() ? v->as<std::string>() : std::string();
}

void PresetsExtension::record(ParameterId control, std::string_view name)
{
	if (meta_ != nullptr) {
		meta_->setMeta(control, MetaManager::kSelectedPresetKey, Value(std::string(name)));
	}
}

void PresetsExtension::restoreSelections()
{
	ParameterService& params = host()->services().parameters();
	for (ParameterId control : controls_) {
		const std::string name = selectedName(control);
		Value current;
		if (!params.getCurrent(control, current).ok()) {
			continue;
		}
		lastIndex_[control] = current.toInt(0);
		const std::vector<PresetMenuEntry> list = entries(control);
		shown_[control] = list;
		if (name.empty()) {
			continue;
		}
		// The host persists a choice by index; the recorded name keeps the selection stable when
		// the menu grows or shrinks between sessions.
		const int row = rowOfSelection(list, name);
		if (row < 0) {
			continue;
		}
		if (row != current.toInt(0) && params.canWrite()) {
			params.setCurrent(control, Value(row));
		}
		lastIndex_[control] = row;
	}
}

void PresetsExtension::onChange(const ChangeEvent& change)
{
	if (change.reason == ChangeReason::PluginEdited || std::find(controls_.begin(), controls_.end(), change.parameter) == controls_.end()) {
		return;
	}
	Value current;
	if (!host()->services().parameters().getCurrent(change.parameter, current).ok()) {
		return;
	}
	select(change.parameter, current.toInt(0));
}

void PresetsExtension::select(ParameterId control, int index)
{
	HostServices& services = host()->services();
	ParameterService& params = services.parameters();
	const std::vector<PresetMenuEntry> list = shownEntries(control);
	auto restore = [&]() {
		const int previous = lastIndex_[control];
		if (previous != index) {
			params.setCurrent(control, Value(previous));
		}
	};
	if (index < 0 || static_cast<std::size_t>(index) >= list.size()) {
		restore();
		return;
	}
	const PresetMenuEntry& entry = list[static_cast<std::size_t>(index)];
	const std::string tag = tagOf(control);
	switch (entry.kind) {
	case PresetMenuEntry::Kind::Default:
		record(control, "Default");
		lastIndex_[control] = index;
		withBrowser(&PresetsExtension::markBrowserSelection);
		return;
	case PresetMenuEntry::Kind::Separator:
		restore();
		return;
	case PresetMenuEntry::Kind::User:
	case PresetMenuEntry::Kind::Plugin: {
		std::optional<Preset> preset;
		const std::vector<Preset> candidates = entry.kind == PresetMenuEntry::Kind::User ? manager_->userPresets(tag) : manager_->pluginPresets(tag);
		for (const Preset& p : candidates) {
			if (p.name == entry.name) {
				preset = p;
				break;
			}
		}
		if (!preset) {
			services.log().warning("The preset " + entry.name + " is no longer available");
			restore();
			stale_ = true;
			return;
		}
		applyAndRecord(control, std::move(*preset));
		lastIndex_[control] = index;
		withBrowser(&PresetsExtension::markBrowserSelection);
		return;
	}
	case PresetMenuEntry::Kind::Browse:
		restore();
		browse(control);
		return;
	case PresetMenuEntry::Kind::Reveal: {
		const std::filesystem::path dir = manager_->userPresetDirectory(tag);
		std::error_code ec;
		std::filesystem::create_directories(dir, ec);
		if (!services.paths().reveal(dir)) {
			services.feedback().message(MessageKind::Message, "ofxgrip.presets.reveal", "User presets live in " + pathText(dir));
		}
		restore();
		return;
	}
	case PresetMenuEntry::Kind::Save: {
		Preset preset = manager_->capture("Preset " + Preset::nowIso8601(), tag);
		preset.createdBy = control;
		if (Error e = manager_->saveUserPreset(preset)) {
			services.feedback().message(MessageKind::Error, "ofxgrip.presets.save", "The preset could not be saved: " + e.message());
		} else if (services.profile().has(Quirk::NoDynamicChoices) || services.profile().has(Quirk::ChoiceOptionsFrozenAfterDescribe)) {
			services.feedback().message(MessageKind::Message, "ofxgrip.presets.save", "Saved " + preset.name + ". It is listed after the host restarts.");
		} else {
			watchUserFolders();
			restore();
			stale_ = true;
			refreshMenus();
			withBrowser(&PresetsExtension::reloadBrowser);
			return;
		}
		restore();
		withBrowser(&PresetsExtension::reloadBrowser);
		return;
	}
	}
}

void PresetsExtension::applyAndRecord(ParameterId control, Preset preset)
{
	preset.createdBy = control;
	if (Error e = manager_->apply(preset)) {
		host()->services().log().warning("Preset " + preset.name + " did not apply cleanly: " + e.describe());
	}
	record(control, preset.name);
}

// ---- The preset browser -------------------------------------------------------------------------

namespace {

constexpr WindowSize kBrowserLeast{420, 320};
constexpr WindowSize kBrowserMost{1280, 960};

}  // namespace

InstanceWindow& PresetsExtension::browserWindow()
{
	if (InstanceWindow* window = windowProvider ? windowProvider() : nullptr) {
		return *window;
	}
	if (ownWindow_ == nullptr) {
		ownWindow_ = std::make_unique<OwnWindow>(host()->manifest().identity.name);
	}
	return *ownWindow_;
}

void PresetsExtension::browse(ParameterId control)
{
	const auto report = [](PresetsExtension& self, const Error& error) {
		if (error) {
			self.host()->services().feedback().message(MessageKind::Error, "ofxgrip.presets.browse", "The preset browser could not open: " + error.message());
		}
	};
	if (isWindowThread()) {
		report(*this, presentBrowser(control));
		return;
	}
	const bool posted = postToWindowThread([link = link_, control, report] {
		if (PresetsExtension* const self = link->extension) {
			report(*self, self->presentBrowser(control));
		}
	});
	if (!posted) {
		report(*this, Error::make(ErrorCode::Unsupported, "This host cannot show the plug-in's window"));
	}
}

Error PresetsExtension::presentBrowser(ParameterId control)
{
	if (!isWindowThread()) {
		return Error::make(ErrorCode::WrongPhase, "The window opens only on the host's main thread");
	}
	if (tags_.find(control) == tags_.end()) {
		return Error::make(ErrorCode::NotFound, "No such presets control").with("parameter", std::to_string(control));
	}
	InstanceWindow& window = browserWindow();
	if (browser_ == nullptr) {
		browser_ = std::make_shared<TileBrowser>();
		browserView_ = makeContentView(browser_, kBrowserLeast);
		if (browserView_ == nullptr) {
			browser_.reset();
			return Error::make(ErrorCode::Unsupported, "This host cannot show the plug-in's window");
		}
		browser_->onPick = [link = link_](const TileItem& item) {
			if (PresetsExtension* const self = link->extension) {
				self->pickInBrowser(item);
			}
		};
		// The view also leaves the window when another content takes its place, so the check waits until that is done.
		browser_->onLeftWindow = [link = link_] {
			postToWindowThread([link] {
				if (PresetsExtension* const self = link->extension) {
					self->browserLeftWindow();
				}
			});
		};
		browsing_ = true;
	}
	browserControl_ = control;
	reloadBrowser();
	if (window.contentView() != browserView_) {
		previousContent_ = window.contentView();
		window.setContentView(browserView_);
	}
	Error error = window.present(kBrowserLeast, kBrowserMost);
	if (error) {
		window.setContentView(previousContent_);
		dropBrowser();
	}
	return error;
}

void PresetsExtension::withBrowser(void (PresetsExtension::*work)())
{
	if (!browsing_.load()) {
		return;
	}
	if (isWindowThread()) {
		(this->*work)();
		return;
	}
	postToWindowThread([link = link_, work] {
		if (PresetsExtension* const self = link->extension) {
			(self->*work)();
		}
	});
}

void PresetsExtension::reloadBrowser()
{
	if (browser_ == nullptr) {
		return;
	}
	const std::string tag = tagOf(browserControl_);
	std::vector<Preset> user = manager_->userPresets(tag);
	const std::vector<Preset> plugin = manager_->pluginPresets(tag);
	std::vector<TileSection> sections = presetBrowserSections(user, plugin);
	if (localize) {
		for (TileSection& section : sections) {
			section.title = localize(section.title);
		}
	}
	browserPresets_ = std::move(user);
	browserPresets_.insert(browserPresets_.end(), plugin.begin(), plugin.end());
	browser_->setSections(std::move(sections));
	markBrowserSelection();
}

void PresetsExtension::markBrowserSelection()
{
	if (browser_ != nullptr) {
		browser_->setSelectedName(selectedName(browserControl_));
	}
}

void PresetsExtension::pickInBrowser(const TileItem& item)
{
	HostServices& services = host()->services();
	if (item.id >= browserPresets_.size()) {
		return;
	}
	const Preset preset = browserPresets_[item.id];
	const ParameterId control = browserControl_;
	// The host can run its event loop inside an action, and a parameter then takes no edit from here.
	std::optional<EditScope> scope;
	if (services.phase() == Phase::None) {
		scope.emplace(services, "Apply " + preset.name);
	}
	if (!scope || !scope->open()) {
		services.log().warning("The preset " + preset.name + " did not apply: the host takes no edit now");
		markBrowserSelection();
		return;
	}
	applyAndRecord(control, preset);
	const PresetMenuEntry::Kind kind = preset.source == PresetSource::User ? PresetMenuEntry::Kind::User : PresetMenuEntry::Kind::Plugin;
	const std::vector<PresetMenuEntry> list = shownEntries(control);
	const auto row = std::find_if(list.begin(), list.end(), [&](const PresetMenuEntry& entry) { return entry.kind == kind && entry.name == preset.name; });
	// A menu the host froze can lack a new preset.
	const int index = row == list.end() ? 0 : static_cast<int>(row - list.begin());
	services.parameters().setCurrent(control, Value(index));
	lastIndex_[control] = index;
}

void PresetsExtension::browserLeftWindow()
{
	if (browser_ == nullptr || browser_->inWindow()) {
		return;
	}
	if (InstanceWindow& window = browserWindow(); window.contentView() == browserView_) {
		window.setContentView(previousContent_);
	}
	dropBrowser();
}

/*! Ends the browser's thread and lets its view go. */
void PresetsExtension::dropBrowser()
{
	browsing_ = false;
	if (browser_ != nullptr) {
		browser_->onPick = nullptr;
		browser_->onLeftWindow = nullptr;
		browser_->stop();
	}
	browser_.reset();
	browserView_.reset();
	previousContent_.reset();
	browserPresets_.clear();
	ownWindow_.reset();
}

OFXGRIP_FXGRIP_NAMESPACE_END
