// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Presets.hpp
	@brief Capturing, applying, listing, and filing presets for one effect instance, and the
	       menu a presets control shows.

	Introduced in OfxGrip 0.3.0. This is FxGrip's `FxGripPresetsAPI_v1` over the host services.
	Capture reads every state parameter's current value plus its tags and meta, and on request
	each animated parameter's keys; apply writes the sections in FxGrip's order (values, tags,
	meta) inside the preset's tag boundary. Presets come
	from three places, listed plug-in then user: the manifest's presets table, `.fxpreset` files
	under the bundle's `Contents/Resources/Presets/<tag>/`, and `.fxpreset` files under the user
	support folder's `Presets/<tag>/`.

	A presets control whose meta entry `presetBrowser` (`kPresetBrowserMeta`) is true has a "Browse
	Presets..." row (OfxGrip 0.5.0). In the JSON manifest it is the parameter's key `browser`. The row
	opens the presets as pictures in the instance's window: the `WindowExtension` the plug-in loaded, or
	a window of the control's own.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/core/FolderWatcher.hpp>
#include <ofxgrip/core/InstanceWindow.hpp>
#include <ofxgrip/core/TileBrowser.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/adapters/fxgrip/MetaManager.hpp>
#include <ofxgrip/adapters/fxgrip/Preset.hpp>

#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! What a capture reads. Introduced in OfxGrip 0.5.0. */
struct PresetCaptureOptions {
	/*! Reads each parameter's keys. A key time is stored as frames from the effect's start,
	    and the preset records the host's frame rate. */
	bool keyframes{false};
	/*! The time values are read at. None reads the current value. */
	std::optional<Time> time;
};

/*! What an apply may relax. */
struct PresetApplyOptions {
	bool ignoreCompatibility{false};   /*!< Skip the plug-in UUID check. */
	bool ignoreTagBoundary{false};     /*!< Write a parameter that does not carry the preset's tag. */
	bool ignoreTags{false};            /*!< Skip the tags section. */
	bool ignoreMeta{false};            /*!< Skip the meta section. */
	/*! Skip the keyframes section and write each parameter's value. Introduced in OfxGrip 0.5.0. */
	bool ignoreKeyframes{false};
	/*! Rewrites a value before it is written, for host conventions that differ (color ranges,
	    point origins). Returning none keeps the value. */
	std::function<std::optional<Value>(const ParameterSpec&, const Value&)> remap;
};

/*! Resolves a manifest preset's keys to IDs. Keys the manifest does not declare are dropped. */
Preset resolveManifestPreset(const EffectManifest& manifest, const ManifestPreset& preset);
/*! Converts a preset value to the shape a parameter stores: an option key to a choice index,
    RGB to RGBA and back, numbers to the numeric kind, anything to a string for string
    parameters. Returns false when the parameter carries no value or no conversion exists. */
bool coercePresetValue(const ParameterSpec& spec, const Value& in, Value& out);
/*! The bundle directory for a path the host reports: the path itself for a `.bundle`, or the
    enclosing bundle of a binary inside one; otherwise the path's directory. */
std::filesystem::path bundleDirectoryFor(const std::filesystem::path& reported);

/*! One row of a presets menu. */
struct PresetMenuEntry {
	enum class Kind : std::uint8_t { Default = 0, Separator, User, Plugin, Reveal, Save, Browse };
	Kind kind{Kind::Default};
	std::string label;
	std::string name;  /*!< The preset's display name for User and Plugin rows. */
	bool operator==(const PresetMenuEntry&) const = default;
};

/*! Builds the menu: Default, the user presets, the plug-in presets, Browse with `browse`, Reveal,
    Save, with separators between non-empty sections. The labels of the fixed rows are localizable. */
std::vector<PresetMenuEntry> presetMenuEntries(const std::vector<Preset>& user, const std::vector<Preset>& plugin, bool browse = false);
/*! The choice options for a menu: the entry's label, with the key `kind:name`. */
std::vector<ChoiceOption> presetMenuOptions(const std::vector<PresetMenuEntry>& entries);
/*! The presets under a directory, sorted by name, tagged with `tag`. */
std::vector<Preset> presetsInDirectory(const std::filesystem::path& directory, std::string_view tag, PresetSource source);
/*! The describe-time menu for a tag from the manifest, the bundle, and the user folder, so a
    host that freezes choice options after describe (Q-RESOLVE-021) still lists every preset
    present at load. */
std::vector<PresetMenuEntry> presetMenuEntriesForTag(const EffectManifest& manifest, const std::filesystem::path& bundlePath, const std::filesystem::path& userSupportDirectory, std::string_view tag, bool browse = false);

/*! Whether a presets control has the Browse row. Introduced in OfxGrip 0.5.0. */
bool showsPresetBrowser(const ParameterSpec& control);
/*! The titles of the browser's sections for the user presets, and for the plug-in presets without a
    category. Introduced in OfxGrip 0.5.0. */
inline constexpr std::string_view kPresetBrowserUserSection = "My Presets";
inline constexpr std::string_view kPresetBrowserBuiltInSection = "Built-in Presets";
/*! The sections of the preset browser: the user presets, then the plug-in presets by category, in the
    order the categories first appear. A tile's `id` counts the user presets and then the plug-in
    presets. A preset without a name is left out, and so is an empty section. Introduced in
    OfxGrip 0.5.0. */
std::vector<TileSection> presetBrowserSections(const std::vector<Preset>& user, const std::vector<Preset>& plugin);

/*! The per-instance preset service. */
class PresetManager {
public:
	PresetManager(EffectHost& host, MetaManager* meta);

	/*! Captures the instance: every state parameter's current value, and its tags and meta,
	    unless the record's app flags opt a section out. Presets controls themselves are not
	    captured. With `options.keyframes`, a parameter whose value is captured also has its
	    keys captured. */
	Preset capture(std::string_view name, std::string_view tag, const PresetCaptureOptions& options = {}) const;
	/*! Whether the preset's plug-in UUID is this effect's, or one of its prior UUIDs. A preset
	    without a plug-in UUID is compatible. */
	bool compatible(const Preset& preset) const;
	/*! Applies the sections in order inside the tag boundary. Values are written at `time`, or
	    at the current time when none is given. A parameter with keys in the preset loses its
	    own keys and receives the preset's, placed from the effect's start. When the preset's
	    frame rate and the host's differ, the key times scale to the host's rate and round to
	    whole frames. A parameter the host marks not animatable receives its value instead. The
	    first failure is returned after the rest applied. */
	Error apply(const Preset& preset, const PresetApplyOptions& options = {}, std::optional<Time> time = std::nullopt);

	std::vector<Preset> manifestPresets(std::string_view tag) const;
	std::vector<Preset> bundlePresets(std::string_view tag) const;
	/*! The manifest presets, then the bundle files. */
	std::vector<Preset> pluginPresets(std::string_view tag) const;
	std::vector<Preset> userPresets(std::string_view tag) const;
	/*! The plug-in presets, then the user presets. */
	std::vector<Preset> presetsForTag(std::string_view tag) const;
	/*! The first preset with a name under a tag, user presets first so a user preset shadows a
	    plug-in preset of the same name. */
	std::optional<Preset> find(std::string_view tag, std::string_view name) const;
	std::vector<PresetMenuEntry> menuEntries(std::string_view tag, bool browse = false) const;

	std::filesystem::path bundlePresetDirectory(std::string_view tag) const;
	std::filesystem::path userPresetDirectory(std::string_view tag) const;
	/*! Writes a preset into the user folder for its tag, named after its display name. Sets
	    the preset's path and source. */
	Error saveUserPreset(Preset& preset) const;
	/*! Watches the user folder for a tag, as FxGrip's `observeTag:observer:` does. The handler
	    runs off the host's thread when a preset file is added, changed, or removed. Null when
	    the folder does not exist yet. Introduced in OfxGrip 0.5.0. */
	std::unique_ptr<FolderWatch> watchUserPresets(std::string_view tag, std::function<void()> handler) const;

private:
	void captureKeyframes(ParameterId id, Preset& out) const;

	EffectHost& host_;
	MetaManager* meta_;
};

/*! The framework extension behind a `Presets` control: lists the presets for the control's
    first tag, applies the one the user picks, records the selection by name in the meta store so
    it survives a reordered menu, and handles the Browse, Reveal, and Save rows. Loaded on every
    instance whose manifest declares a presets control. */
class PresetsExtension final : public Extension {
public:
	/*! `meta` is the instance's meta manager, or null on an effect without one; selections are
	    then not recorded. */
	explicit PresetsExtension(MetaManager* meta = nullptr);
	~PresetsExtension() override;
	std::string name() const override { return "Presets"; }
	std::vector<EventId> interests() const override;
	int priority(EventId id) const override;
	void handle(Event& event) override;
	bool load(EffectHost& host, int index) override;

	PresetManager& manager() noexcept { return *manager_; }
	/*! The controls the extension drives. */
	const std::vector<ParameterId>& controls() const noexcept { return controls_; }
	/*! The menu the presets on disk give a control now. */
	std::vector<PresetMenuEntry> entries(ParameterId control) const;
	/*! The menu the host shows for a control: the one a selection's index refers to. */
	std::vector<PresetMenuEntry> shownEntries(ParameterId control) const;
	/*! Whether a user folder changed since the menus were last rebuilt. */
	bool menusStale() const noexcept { return stale_.load(); }
	/*! The recorded selection name of a control, or empty. */
	std::string selectedName(ParameterId control) const;
	/*! The tag a control lists. */
	std::string tagOf(ParameterId control) const;

	/*! The window the browser opens in, asked at each opening. Without one, or when it answers null,
	    the browser has a window of its own. Introduced in OfxGrip 0.5.0. */
	std::function<InstanceWindow*()> windowProvider;
	/*! Turns a text of the browser into the user's language. Introduced in OfxGrip 0.5.0. */
	std::function<std::string(std::string_view)> localize;
	/*! Opens the browser for a control, or brings it to the front. Call it on the window thread.
	    `Unsupported` where no window can open. Introduced in OfxGrip 0.5.0. */
	Error presentBrowser(ParameterId control);
	/*! The browser, or null while it is closed. Introduced in OfxGrip 0.5.0. */
	const std::shared_ptr<TileBrowser>& browser() const noexcept { return browser_; }

private:
	void restoreSelections();
	void watchUserFolders();
	void refreshMenus();
	void onChange(const ChangeEvent& change);
	void select(ParameterId control, int index);
	void record(ParameterId control, std::string_view name);
	void applyAndRecord(ParameterId control, Preset preset);
	void browse(ParameterId control);
	void reloadBrowser();
	void markBrowserSelection();
	void pickInBrowser(const TileItem& item);
	void browserLeftWindow();
	void dropBrowser();
	InstanceWindow& browserWindow();

	/*! What work on the window thread and the browser's handlers reach the extension through. */
	struct Link {
		std::atomic<PresetsExtension*> extension{nullptr};
	};
	/*! Runs work on the window thread, now or later, while the browser is open. */
	void withBrowser(void (PresetsExtension::*work)());
	class OwnWindow;

	std::unique_ptr<PresetManager> manager_;
	MetaManager* meta_{nullptr};
	std::vector<ParameterId> controls_;
	std::map<ParameterId, std::string> tags_;
	std::map<ParameterId, int> lastIndex_;
	std::map<ParameterId, std::vector<PresetMenuEntry>> shown_;
	std::atomic<bool> stale_{false};
	std::shared_ptr<Link> link_;
	std::atomic<bool> browsing_{false};
	ParameterId browserControl_{kParameterIdNone};
	/*! The presets on show, by the tiles' `id`. */
	std::vector<Preset> browserPresets_;
	std::shared_ptr<TileBrowser> browser_;
	NativeView browserView_;
	/*! What the window showed before the browser. */
	NativeView previousContent_;
	std::unique_ptr<OwnWindow> ownWindow_;
	// Declared last: a watch's handler writes stale_, so the watches end first.
	std::map<std::string, std::unique_ptr<FolderWatch>> watches_;
};

OFXGRIP_FXGRIP_NAMESPACE_END
