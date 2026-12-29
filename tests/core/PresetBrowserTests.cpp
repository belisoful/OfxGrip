// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// A preset's media files, and the preset browser behind a presets control. The window is a fake.
#include <ofxgrip/core/ManifestJson.hpp>
#include <ofxgrip/core/MetaExtension.hpp>
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/Presets.hpp>
#include <ofxgrip/core/WindowExtension.hpp>

#include "FakeServices.hpp"

#include "../TestEnvironment.hpp"
#include "../WindowThreadPump.hpp"
#if defined(_WIN32)
#include "WinTestHost.hpp"
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

enum : ParameterId { kAmount = 1, kControl = 2 };
using Kind = PresetMenuEntry::Kind;

std::filesystem::path freshDirectory(const char* name)
{
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-browser-" + currentTestTag()) / name;
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir, ec);
	// The lookup resolves symbolic links, and the temporary folder can sit behind one.
	return std::filesystem::canonical(dir);
}

void writeFile(const std::filesystem::path& file)
{
	std::filesystem::create_directories(file.parent_path());
	std::ofstream(file) << "x";
}

}  // namespace

// ---- Media files --------------------------------------------------------------------------------

TEST(PresetMedia, TheFileFormCarriesTheThreeTexts)
{
	Preset preset;
	EXPECT_EQ(preset.serialize().find("Thumbnail"), std::string::npos);
	preset.name = "Glow";
	preset.category = "Warm";
	preset.thumbnail = "thumbs/glow.png";
	preset.preview = "movies/glow.mov";
	preset.mediaDirectory = "elsewhere";
	const std::string text = preset.serialize();
	EXPECT_EQ(text.find("elsewhere"), std::string::npos);
	Preset copy;
	ASSERT_TRUE(Preset::parse(text, copy).ok());
	EXPECT_EQ(copy.category, "Warm");
	EXPECT_EQ(copy.thumbnail, "thumbs/glow.png");
	EXPECT_EQ(copy.preview, "movies/glow.mov");
	// A value of another type is dropped.
	Preset mistyped;
	ASSERT_TRUE(Preset::fromPlist(PlistValue(PlistDict{{presetkeys::kFxGripCategory, PlistValue(1.0)}, {presetkeys::kFxGripThumbnail, PlistValue(true)}}), mistyped).ok());
	EXPECT_EQ(mistyped.category, "");
	EXPECT_EQ(mistyped.thumbnail, "");
}

TEST(PresetMedia, AFileBesideThePresetIsFoundByItsBaseName)
{
	const std::filesystem::path folder = freshDirectory("media");
	Preset preset;
	preset.name = "Another Name";
	EXPECT_TRUE(preset.thumbnailFile().empty());
	ASSERT_TRUE(preset.save(folder / "Glow.fxpreset").ok());
	ASSERT_TRUE(Preset::load(folder / "Glow.fxpreset", preset).ok());
	EXPECT_TRUE(preset.thumbnailFile().empty());
	EXPECT_TRUE(preset.previewFile().empty());
	writeFile(folder / "Glow.tiff");
	writeFile(folder / "Glow.m4v");
	EXPECT_EQ(preset.thumbnailFile(), folder / "Glow.tiff");
	EXPECT_EQ(preset.previewFile(), folder / "Glow.m4v");
	// The types are tried in their order.
	writeFile(folder / "Glow.png");
	writeFile(folder / "Glow.mov");
	EXPECT_EQ(preset.thumbnailFile(), folder / "Glow.png");
	EXPECT_EQ(preset.previewFile(), folder / "Glow.mov");
}

TEST(PresetMedia, AStatedFileWinsWhenItExists)
{
	const std::filesystem::path folder = freshDirectory("media");
	Preset preset;
	preset.mediaDirectory = folder;
	EXPECT_TRUE(preset.thumbnailFile().empty());
	preset.name = "Table Preset";
	preset.thumbnail = "thumbs/custom.png";
	writeFile(folder / "Table Preset.png");
	EXPECT_EQ(preset.thumbnailFile(), folder / "Table Preset.png");
	writeFile(folder / "thumbs" / "custom.png");
	EXPECT_EQ(preset.thumbnailFile(), folder / "thumbs" / "custom.png");
}

TEST(PresetMedia, APathOutOfTheMediaFolderIsIgnored)
{
	const std::filesystem::path folder = freshDirectory("media");
	const std::filesystem::path media = folder / "media";
	writeFile(folder / "outside.png");
	writeFile(media / "inside.png");
	writeFile(media / "folder.png" / "placeholder");
	Preset preset;
	preset.mediaDirectory = media;
	for (const std::string& path : {std::string("../outside.png"), pathText(folder / "outside.png"), pathText(media / "inside.png"), std::string("folder.png"), std::string("."), std::string("sub/../../outside.png")}) {
		preset.thumbnail = path;
		EXPECT_TRUE(preset.thumbnailFile().empty()) << path;
	}
	preset.thumbnail = "sub/../inside.png";
	EXPECT_EQ(preset.thumbnailFile(), media / "inside.png");
	// A name with a path in it reaches no further.
	preset.thumbnail.clear();
	preset.name = "../outside";
	EXPECT_TRUE(preset.thumbnailFile().empty());
	std::error_code ec;
	std::filesystem::create_symlink(folder / "outside.png", media / "link.png", ec);
	if (!ec) {
		preset.thumbnail = "link.png";
		EXPECT_TRUE(preset.thumbnailFile().empty());
	}
}

// ---- The manifest and the sections --------------------------------------------------------------

namespace {

EffectManifest manifest(bool browse = true)
{
	EffectManifest m;
	m.identity.ofxId = "com.test.browser";
	m.identity.uuid = "11111111-2222-4333-8444-555555555555";
	m.identity.name = "Browser";
	m.parameters.push_back(ParameterSpec::floatParam(kAmount, "amount", "Amount", 0.5, 0, 1).withTags({"look"}));
	ParameterSpec control = ParameterSpec::menuParam(kControl, "presets", "Presets", {{"default", "Default"}}, 0);
	control.type = ParameterType::Presets;
	control.tags = {"look"};
	if (browse) {
		control.meta[kPresetBrowserMeta] = Value(true);
	}
	m.parameters.push_back(control);
	const auto add = [&](const char* name, const char* category, double amount) {
		ManifestPreset preset;
		preset.name = name;
		preset.tag = "look";
		preset.category = category;
		preset.thumbnail = std::string(name) + "-thumb.png";
		preset.preview = std::string(name) + ".mov";
		preset.values["amount"] = Value(amount);
		m.presets.push_back(preset);
	};
	add("Warm", "Tones", 0.9);
	add("Plain", "", 0.2);
	add("Cold", "Tones", 0.1);
	return m;
}

std::vector<std::string> titles(const std::vector<TileSection>& sections)
{
	std::vector<std::string> out;
	for (const TileSection& section : sections) {
		out.push_back(section.title);
	}
	return out;
}

}  // namespace

TEST(PresetBrowser, TheManifestTextKeepsTheBrowserAndTheMedia)
{
	const EffectManifest m = manifest();
	const std::string text = writeManifestJson(m);
	EXPECT_NE(text.find("\"browser\""), std::string::npos);
	EffectManifest copy;
	ASSERT_TRUE(parseManifestJson(text, copy).ok());
	EXPECT_EQ(copy.presets, m.presets);
	EXPECT_TRUE(showsPresetBrowser(*copy.find(kControl)));
	EXPECT_FALSE(showsPresetBrowser(*copy.find(kAmount)));
	EXPECT_FALSE(showsPresetBrowser(*manifest(false).find(kControl)));
}

TEST(PresetBrowser, AResolvedPresetKeepsItsMediaTexts)
{
	const EffectManifest m = manifest();
	const Preset warm = resolveManifestPreset(m, m.presets[0]);
	EXPECT_EQ(warm.category, "Tones");
	EXPECT_EQ(warm.thumbnail, "Warm-thumb.png");
	EXPECT_EQ(warm.preview, "Warm.mov");
}

TEST(PresetBrowser, TheSectionsFollowTheCategories)
{
	const EffectManifest m = manifest();
	std::vector<Preset> plugin;
	for (const ManifestPreset& preset : m.presets) {
		plugin.push_back(resolveManifestPreset(m, preset));
	}
	Preset mine;
	mine.name = "Mine";
	mine.category = "Tones";
	const std::vector<TileSection> sections = presetBrowserSections({mine, Preset{}}, plugin);
	EXPECT_EQ(titles(sections), (std::vector<std::string>{"My Presets", "Tones", "Built-in Presets"}));
	ASSERT_EQ(sections[1].items.size(), 2u);
	EXPECT_EQ(sections[0].items.size(), 1u);
	EXPECT_EQ(sections[1].items[0].id, 2u);
	EXPECT_EQ(sections[1].items[1].id, 4u);
	EXPECT_EQ(sections[1].items[1].name, "Cold");
	EXPECT_EQ(sections[1].items[1].keywords, "Tones");
	EXPECT_EQ(sections[2].items[0].id, 3u);
	EXPECT_TRUE(presetBrowserSections({}, {}).empty());
}

TEST(PresetBrowser, TheRowStandsBeforeReveal)
{
	const std::vector<PresetMenuEntry> with = presetMenuEntries({}, {}, true);
	const std::vector<PresetMenuEntry> without = presetMenuEntries({}, {});
	ASSERT_EQ(with.size(), without.size() + 1);
	const auto row = std::find_if(with.begin(), with.end(), [](const PresetMenuEntry& e) { return e.kind == Kind::Browse; });
	ASSERT_NE(row, with.end());
	EXPECT_EQ(row->label, "Browse Presets...");
	EXPECT_EQ((row + 1)->kind, Kind::Reveal);
	EXPECT_EQ(presetMenuOptions(with)[static_cast<std::size_t>(row - with.begin())].key, "browse");
}

// ---- The control --------------------------------------------------------------------------------

namespace {

struct Shown {
	int windows{0};
	WindowRequest request;
	NativeView content;
	std::function<void()> closed;
	bool refuse{false};
};
Shown gShown;

class FakeWindow final : public NativeWindow {
public:
	FakeWindow() { ++gShown.windows; }
	~FakeWindow() override
	{
		--gShown.windows;
		gShown.content.reset();
	}
	void show() override {}
	void* parentView() const noexcept override { return nullptr; }
	void setContent(NativeView view) override { gShown.content = std::move(view); }
};

class PresetBrowserControlTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		gShown = {};
		setNativeWindowFactory([](const WindowRequest& request, std::function<void()> closed) -> std::unique_ptr<NativeWindow> {
			if (gShown.refuse) {
				return nullptr;
			}
			gShown.request = request;
			gShown.closed = std::move(closed);
			return std::make_unique<FakeWindow>();
		});
		host.fakes().pathService.support = freshDirectory("support");
		host.fakes().hostProfile.override(Quirk::NoDynamicChoices, false);
		meta = static_cast<MetaExtension*>(system->load(std::make_unique<MetaExtension>()));
		presets = static_cast<PresetsExtension*>(system->load(std::make_unique<PresetsExtension>(&meta->manager())));
		host.post(EventId::CreateInstance);
	}
	void TearDown() override
	{
		system.reset();
		setNativeWindowFactory(nullptr);
		gShown = {};
	}

	int rowOf(Kind kind, std::string_view name = {}) const
	{
		const std::vector<PresetMenuEntry> rows = presets->shownEntries(kControl);
		const auto row = std::find_if(rows.begin(), rows.end(), [&](const PresetMenuEntry& e) { return e.kind == kind && (name.empty() || e.name == name); });
		return row == rows.end() ? -1 : static_cast<int>(row - rows.begin());
	}
	void choose(int row)
	{
		host.fakes().currentPhase = Phase::InstanceChanged;
		host.params().valueRef(kControl) = Value(row);
		EXPECT_TRUE(host.change("presets").ok());
		host.fakes().currentPhase = Phase::None;
	}
	const TileBrowser& browser() const { return *presets->browser(); }
	/*! Clicks the tile with a name. */
	void click(std::string_view name)
	{
		const std::shared_ptr<TileBrowser> shown = presets->browser();
		for (std::size_t s = 0; s < shown->sections().size(); ++s) {
			for (std::size_t i = 0; i < shown->sections()[s].items.size(); ++i) {
				if (shown->sections()[s].items[i].name == name) {
					const RectD r = shown->pictureBounds({s, i});
					shown->mouseDown({{r.x1 + 5, r.y1 + 5}, {}, 1});
					return;
				}
			}
		}
		ADD_FAILURE() << "no tile " << name;
	}
	double amount() { return host.params().valueRef(kAmount).toDouble(); }

#if defined(_WIN32)
	WinTestHost window;
#endif
	FakeEffectHost host{manifest()};
	std::unique_ptr<ExtensionSystem> system{std::make_unique<ExtensionSystem>(host)};
	MetaExtension* meta{nullptr};
	PresetsExtension* presets{nullptr};
};

}  // namespace

#if defined(__APPLE__) || defined(_WIN32)

TEST_F(PresetBrowserControlTest, TheRowOpensTheBrowserAndAPickApplies)
{
	choose(rowOf(Kind::Plugin, "Plain"));
	EXPECT_EQ(amount(), 0.2);
	choose(rowOf(Kind::Browse));
	// The menu goes back to the last preset.
	EXPECT_EQ(host.params().valueRef(kControl), Value(rowOf(Kind::Plugin, "Plain")));
	ASSERT_NE(presets->browser(), nullptr);
	EXPECT_EQ(gShown.windows, 1);
	EXPECT_NE(gShown.content, nullptr);
	EXPECT_EQ(gShown.request.title, "Browser");
	EXPECT_EQ(gShown.request.size, (WindowSize{420, 320}));
	EXPECT_EQ(browser().selectedName(), "Plain");
	EXPECT_EQ(titles(browser().sections()), (std::vector<std::string>{"Tones", "Built-in Presets"}));

	click("Cold");
	EXPECT_EQ(amount(), 0.1);
	EXPECT_EQ(presets->selectedName(kControl), "Cold");
	EXPECT_EQ(host.params().valueRef(kControl), Value(rowOf(Kind::Plugin, "Cold")));
	// The browser stays open, and a choice in the menu moves its mark.
	EXPECT_EQ(gShown.windows, 1);
	choose(rowOf(Kind::Plugin, "Warm"));
	EXPECT_EQ(browser().selectedName(), "Warm");
	// The row brings the open browser to the front.
	const TileBrowser* const first = &browser();
	choose(rowOf(Kind::Browse));
	EXPECT_EQ(&browser(), first);
	EXPECT_EQ(gShown.windows, 1);
}

TEST_F(PresetBrowserControlTest, ASavedPresetJoinsTheBrowser)
{
	choose(rowOf(Kind::Browse));
	host.params().valueRef(kAmount) = Value(0.66);
	choose(rowOf(Kind::Save));
	ASSERT_EQ(browser().sections().size(), 3u);
	EXPECT_EQ(browser().sections()[0].title, kPresetBrowserUserSection);
	const std::string name = browser().sections()[0].items[0].name;
	host.params().valueRef(kAmount) = Value(0.0);
	click(name);
	EXPECT_EQ(amount(), 0.66);
	EXPECT_EQ(host.params().valueRef(kControl), Value(rowOf(Kind::User, name)));
}

TEST_F(PresetBrowserControlTest, TheTitlesAreLocalized)
{
	presets->localize = [](std::string_view text) { return "<" + std::string(text) + ">"; };
	choose(rowOf(Kind::Browse));
	EXPECT_EQ(titles(browser().sections()), (std::vector<std::string>{"<Tones>", "<Built-in Presets>"}));
}

TEST_F(PresetBrowserControlTest, TheEffectsWindowGetsItsContentBack)
{
	auto* const effectWindow = static_cast<WindowExtension*>(system->load(std::make_unique<WindowExtension>()));
	presets->windowProvider = [&]() -> InstanceWindow* { return effectWindow; };
	const auto own = std::make_shared<TileBrowser>();
	const NativeView before = makeContentView(own, {100, 100});
	effectWindow->setContentView(before);
	choose(rowOf(Kind::Browse));
	EXPECT_NE(effectWindow->contentView(), before);
	EXPECT_TRUE(effectWindow->presented());
	const std::shared_ptr<TileBrowser> shown = presets->browser();
	shown->movedToWindow(true);
	shown->movedToWindow(false);
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return presets->browser() == nullptr; }));
	EXPECT_EQ(effectWindow->contentView(), before);
	// The view that left takes no more picks.
	shown->mouseDown({{40, 200}, {}, 1});
	EXPECT_EQ(amount(), 0.5);
}

TEST_F(PresetBrowserControlTest, ANewContentOfTheEffectStays)
{
	auto* const effectWindow = static_cast<WindowExtension*>(system->load(std::make_unique<WindowExtension>()));
	presets->windowProvider = [&]() -> InstanceWindow* { return effectWindow; };
	choose(rowOf(Kind::Browse));
	const NativeView other = makeContentView(std::make_shared<TileBrowser>(), {100, 100});
	effectWindow->setContentView(other);
	presets->browser()->movedToWindow(true);
	presets->browser()->movedToWindow(false);
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return presets->browser() == nullptr; }));
	EXPECT_EQ(effectWindow->contentView(), other);
}

TEST_F(PresetBrowserControlTest, AViewThatMovesBackKeepsTheBrowser)
{
	choose(rowOf(Kind::Browse));
	presets->browser()->movedToWindow(true);
	presets->browser()->movedToWindow(false);
	presets->browser()->movedToWindow(true);
	bool passed = false;
	postToWindowThread([&] { passed = true; });
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return passed; }));
	EXPECT_NE(presets->browser(), nullptr);
}

TEST_F(PresetBrowserControlTest, APickInsideAHostActionChangesNothing)
{
	choose(rowOf(Kind::Browse));
	host.fakes().currentPhase = Phase::Render;
	click("Cold");
	host.fakes().currentPhase = Phase::None;
	EXPECT_EQ(amount(), 0.5);
	EXPECT_EQ(browser().selectedName(), presets->selectedName(kControl));
}

TEST_F(PresetBrowserControlTest, TheBrowserEndsWithItsInstance)
{
	choose(rowOf(Kind::Browse));
	const std::shared_ptr<TileBrowser> shown = presets->browser();
	host.post(EventId::DestroyInstance);
	EXPECT_EQ(presets->browser(), nullptr);
	EXPECT_EQ(gShown.windows, 0);
	shown->mouseDown({{40, 200}, {}, 1});
	EXPECT_EQ(amount(), 0.5);
}

TEST_F(PresetBrowserControlTest, AnotherThreadPostsTheOpening)
{
	const int row = rowOf(Kind::Browse);
	std::thread([&] { choose(row); }).join();
	EXPECT_EQ(presets->browser(), nullptr);
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return presets->browser() != nullptr; }));
	EXPECT_EQ(gShown.windows, 1);
	Error error;
	std::thread([&] { error = presets->presentBrowser(kControl); }).join();
	EXPECT_EQ(error.code(), ErrorCode::WrongPhase);
}

TEST_F(PresetBrowserControlTest, AWindowThatCannotOpenIsReported)
{
	gShown.refuse = true;
	choose(rowOf(Kind::Browse));
	EXPECT_EQ(presets->browser(), nullptr);
	ASSERT_EQ(host.fakes().feedbackService.messages.size(), 1u);
	EXPECT_NE(host.fakes().feedbackService.messages[0].find("preset browser"), std::string::npos);
	EXPECT_EQ(presets->presentBrowser(kAmount).code(), ErrorCode::NotFound);
}

#else

TEST_F(PresetBrowserControlTest, WithoutWindowsTheRowReportsIt)
{
	choose(rowOf(Kind::Browse));
	EXPECT_EQ(presets->browser(), nullptr);
	EXPECT_EQ(host.fakes().feedbackService.messages.size(), 1u);
}

#endif
