// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The tile grid without a window: the search, the layout, the events, and the thread that reads the files.
#include <ofxgrip/core/TileBrowser.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace ofxgrip;

namespace {

using Place = TileBrowser::Place;

ImageBuffer picture(std::uint8_t red)
{
	ImageDesc desc;
	desc.bounds = {0, 0, 4, 2};
	desc.depth = BitDepth::UInt8;
	ImageBuffer out(desc);
	std::fill(out.bytes().begin(), out.bytes().end(), red);
	return out;
}

/*! What the browser's thread asked for. */
struct Files {
	std::mutex mutex;
	std::vector<std::string> images;
	std::vector<std::string> movies;
	std::atomic<int> frames{0};
	std::atomic<int> open{0};
	std::atomic<double> latest{0};

	std::size_t imageCount()
	{
		const std::lock_guard<std::mutex> lock(mutex);
		return images.size();
	}
};

class FakeMovie final : public MovieReader {
public:
	explicit FakeMovie(Files& files) : files_(files) { ++files_.open; }
	~FakeMovie() override { --files_.open; }
	double duration() const noexcept override { return 0.2; }
	std::optional<ImageBuffer> pictureAt(double seconds) override
	{
		++files_.frames;
		files_.latest = std::max(files_.latest.load(), seconds);
		return picture(77);
	}

private:
	Files& files_;
};

template <typename Condition>
bool waitUntil(Condition condition)
{
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (!condition()) {
		if (std::chrono::steady_clock::now() > deadline) {
			return false;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	return true;
}

class TileBrowserTest : public ::testing::Test {
protected:
	TileBrowserTest()
	{
		TileMediaReader reader;
		reader.readImage = [this](const std::filesystem::path& file, int longestSide) -> std::optional<ImageBuffer> {
			EXPECT_GT(longestSide, 100);
			{
				const std::lock_guard<std::mutex> lock(files.mutex);
				files.images.push_back(file.generic_string());
			}
			if (file == "throws.png") {
				throw std::runtime_error("unreadable");
			}
			return file == "broken.png" ? std::nullopt : std::optional(picture(200));
		};
		reader.openMovie = [this](const std::filesystem::path& file, int) -> std::unique_ptr<MovieReader> {
			const std::lock_guard<std::mutex> lock(files.mutex);
			files.movies.push_back(file.generic_string());
			return std::make_unique<FakeMovie>(files);
		};
		browser = std::make_shared<TileBrowser>(std::move(reader));
		browser->invalidate = [this] { ++redraws; };
		browser->onPick = [this](const TileItem& item) { picks.push_back(item.id); };
		// Two columns.
		browser->setSize({420, 320});
	}

	static TileItem item(std::size_t id, std::string name, std::string keywords = {}, std::filesystem::path image = {}, std::filesystem::path movie = {})
	{
		return {id, std::move(name), std::move(keywords), std::move(image), std::move(movie)};
	}
	/*! Five user tiles and three built-in ones. */
	void showEight()
	{
		std::vector<TileSection> sections{{"Mine", {}}, {"Built-in", {}}};
		for (std::size_t i = 0; i < 8; ++i) {
			sections[i < 5 ? 0 : 1].items.push_back(item(i, "Tile " + std::to_string(i), i == 6 ? "Crème" : ""));
		}
		browser->setSections(std::move(sections));
	}
	std::vector<DrawRecord> drawn()
	{
		RecordingDrawKit kit;
		browser->draw(kit);
		return kit.records;
	}
	bool draws(const std::string& text)
	{
		const std::vector<DrawRecord> records = drawn();
		return std::any_of(records.begin(), records.end(), [&](const DrawRecord& r) { return r.text == text; });
	}
	/*! The red value of the first drawn image, or -1. */
	int drawnImage()
	{
		for (const DrawRecord& record : drawn()) {
			if (record.op == "image") {
				return record.image.bytes()[0];
			}
		}
		return -1;
	}
	Point2D middleOf(const Place& place) const
	{
		const RectD r = browser->pictureBounds(place);
		return {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2};
	}
	void press(const Point2D& at) { browser->mouseDown({at, {}, 1}); browser->mouseUp({at, {}, 1}); }
	bool type(const std::string& text)
	{
		return std::all_of(text.begin(), text.end(), [&](char c) { return browser->keyDown(c, {}); });
	}

	Files files;
	std::shared_ptr<TileBrowser> browser;
	std::vector<std::size_t> picks;
	int redraws{0};
};

}  // namespace

TEST(MatchingSections, LooksInTheNamesAndTheKeywords)
{
	const std::vector<TileSection> sections{{"A", {{0, "Warm", "", {}, {}}, {1, "Cold", "Weather", {}, {}}, {2, "", "Warm", {}, {}}}}, {"B", {{3, "Glow", "", {}, {}}}}, {"C", {}}};
	const std::vector<TileSection> all = matchingSections(sections, "");
	ASSERT_EQ(all.size(), 2u);
	EXPECT_EQ(all[0].items.size(), 2u);
	const std::vector<TileSection> weather = matchingSections(sections, "weather");
	ASSERT_EQ(weather.size(), 1u);
	EXPECT_EQ(weather[0].items[0].id, 1u);
	// The name and the keywords are searched one by one.
	EXPECT_TRUE(matchingSections(sections, "dw").empty());
}

TEST_F(TileBrowserTest, AClickPicksATile)
{
	showEight();
	press(middleOf({0, 1}));
	EXPECT_EQ(picks, std::vector<std::size_t>{1});
	EXPECT_EQ(browser->selected(), (Place{0, 1}));
	EXPECT_EQ(browser->selectedName(), "Tile 1");
	// The space between two tiles picks nothing.
	const RectD left = browser->pictureBounds({0, 0});
	press({left.x2 + 10, left.y1 + 10});
	EXPECT_EQ(picks.size(), 1u);
	// The first tile of the next row lies below the first.
	EXPECT_LT(browser->pictureBounds({0, 2}).y2, left.y1);
	EXPECT_EQ(browser->pictureBounds({0, 2}).x1, left.x1);
}

TEST_F(TileBrowserTest, TheMarkFollowsTheName)
{
	showEight();
	browser->setSelectedName("Tile 6");
	EXPECT_EQ(browser->selected(), (Place{1, 1}));
	browser->setSearchText("creme");
	EXPECT_EQ(browser->selected(), (Place{0, 0}));
	browser->setSearchText("Tile 1");
	EXPECT_FALSE(browser->selected().has_value());
	browser->setSearchText("");
	EXPECT_EQ(browser->selected(), (Place{1, 1}));
	browser->setSelectedName("");
	EXPECT_FALSE(browser->selected().has_value());
	EXPECT_TRUE(picks.empty());
}

TEST_F(TileBrowserTest, TypingSearches)
{
	showEight();
	EXPECT_TRUE(draws("Search"));
	EXPECT_TRUE(type("le 3"));
	EXPECT_EQ(browser->searchText(), "le 3");
	ASSERT_EQ(browser->sections().size(), 1u);
	EXPECT_EQ(browser->sections()[0].items[0].id, 3u);
	EXPECT_TRUE(draws("le 3"));
	EXPECT_FALSE(draws("Tile 2"));
	EXPECT_TRUE(browser->keyDown(kOverlayKeyBackSpace, {}));
	EXPECT_EQ(browser->searchText(), "le ");
	EXPECT_EQ(browser->sections().size(), 2u);
	// A whole character goes, not one byte.
	browser->setSearchText("");
	EXPECT_TRUE(browser->keyDown(0xE8, {}));
	EXPECT_EQ(browser->searchText(), "\xC3\xA8");
	EXPECT_TRUE(browser->keyDown(0x5149, {}));
	EXPECT_TRUE(browser->keyDown(kOverlayKeyBackSpace, {}));
	EXPECT_TRUE(browser->keyDown(kOverlayKeyBackSpace, {}));
	EXPECT_EQ(browser->searchText(), "");
	EXPECT_TRUE(browser->keyDown(kOverlayKeyBackSpace, {}));
	// Escape clears the search, and goes to the window when there is none.
	type("x");
	EXPECT_TRUE(browser->keyDown(kOverlayKeyEscape, {}));
	EXPECT_EQ(browser->searchText(), "");
	EXPECT_FALSE(browser->keyDown(kOverlayKeyEscape, {}));
	// So does the button in the field.
	type("x");
	press({420 - 20, 320 - 20});
	EXPECT_EQ(browser->searchText(), "");
}

TEST_F(TileBrowserTest, TheHostKeepsItsShortcuts)
{
	showEight();
	EXPECT_FALSE(browser->keyDown('z', OverlayModifiers{}.set(OverlayModifier::Command)));
	EXPECT_FALSE(browser->keyDown('z', OverlayModifiers{}.set(OverlayModifier::Control)));
	EXPECT_FALSE(browser->keyDown('z', OverlayModifiers{}.set(OverlayModifier::Alt)));
	EXPECT_FALSE(browser->keyDown(kOverlayKeyReturn, {}));
	EXPECT_FALSE(browser->keyDown(0xF704, {}));
	EXPECT_EQ(browser->searchText(), "");
	// AltGr types on Windows.
	EXPECT_TRUE(browser->keyDown('@', OverlayModifiers{}.set(OverlayModifier::Control).set(OverlayModifier::Alt)));
	EXPECT_EQ(browser->searchText(), "@");
}

TEST_F(TileBrowserTest, TheArrowKeysMoveThePick)
{
	showEight();
	const auto pressed = [&](int key) {
		EXPECT_TRUE(browser->keyDown(key, {}));
		return *browser->selected();
	};
	EXPECT_EQ(pressed(kOverlayKeyRight), (Place{0, 0}));
	EXPECT_EQ(pressed(kOverlayKeyRight), (Place{0, 1}));
	EXPECT_EQ(pressed(kOverlayKeyDown), (Place{0, 3}));
	// The last row is shorter.
	EXPECT_EQ(pressed(kOverlayKeyDown), (Place{0, 4}));
	EXPECT_EQ(pressed(kOverlayKeyDown), (Place{1, 0}));
	EXPECT_EQ(pressed(kOverlayKeyRight), (Place{1, 1}));
	EXPECT_EQ(pressed(kOverlayKeyUp), (Place{0, 4}));
	EXPECT_EQ(pressed(kOverlayKeyRight), (Place{1, 0}));
	EXPECT_EQ(pressed(kOverlayKeyLeft), (Place{0, 4}));
	EXPECT_EQ(pressed(kOverlayKeyUp), (Place{0, 2}));
	EXPECT_EQ(pressed(kOverlayKeyUp), (Place{0, 0}));
	const std::size_t count = picks.size();
	EXPECT_EQ(pressed(kOverlayKeyUp), (Place{0, 0}));
	EXPECT_EQ(pressed(kOverlayKeyLeft), (Place{0, 0}));
	EXPECT_EQ(picks.size(), count);
	// The picked tile is in view, and not under the section's title.
	browser->keyDown(kOverlayKeyEnd, {});
	pressed(kOverlayKeyRight);
	EXPECT_EQ(browser->tileAt(middleOf({0, 1})), (Place{0, 1}));
	browser->setSections({});
	EXPECT_TRUE(browser->keyDown(kOverlayKeyDown, {}));
	EXPECT_EQ(picks.size(), count + 1);
}

TEST_F(TileBrowserTest, Scrolls)
{
	showEight();
	const double most = browser->maximumScroll();
	ASSERT_GT(most, 200);
	const Point2D inside{100, 100};
	EXPECT_TRUE(browser->scrolled(inside, {0, -50}));
	EXPECT_EQ(browser->scrollOffset(), 50);
	EXPECT_TRUE(browser->scrolled(inside, {0, 500}));
	EXPECT_EQ(browser->scrollOffset(), 0);
	browser->keyDown(kOverlayKeyPageDown, {});
	EXPECT_GT(browser->scrollOffset(), 200);
	browser->keyDown(kOverlayKeyPageUp, {});
	EXPECT_EQ(browser->scrollOffset(), 0);
	browser->keyDown(kOverlayKeyEnd, {});
	EXPECT_EQ(browser->scrollOffset(), most);
	// The last tile's name is above the lower edge.
	EXPECT_GT(browser->pictureBounds({1, 2}).y1, 26);
	browser->keyDown(kOverlayKeyHome, {});
	EXPECT_EQ(browser->scrollOffset(), 0);
	// The bar takes a press in its track and follows a drag to the end.
	browser->mouseDown({{416, 5}, {}, 1});
	EXPECT_EQ(browser->scrollOffset(), most);
	browser->mouseDragged({{300, 500}, {}, 1});
	EXPECT_EQ(browser->scrollOffset(), 0);
	browser->mouseUp({{300, 500}, {}, 1});
	browser->mouseDragged({{300, 5}, {}, 1});
	EXPECT_EQ(browser->scrollOffset(), 0);
	EXPECT_TRUE(picks.empty());
	// A larger view and a narrower search leave no empty space below the tiles.
	browser->keyDown(kOverlayKeyEnd, {});
	browser->setSearchText("Tile 7");
	EXPECT_EQ(browser->maximumScroll(), 0);
	EXPECT_EQ(browser->scrollOffset(), 0);
}

TEST_F(TileBrowserTest, ALargerViewKeepsTheTilesInReach)
{
	showEight();
	browser->keyDown(kOverlayKeyEnd, {});
	browser->setSize({1280, 960});
	EXPECT_EQ(browser->maximumScroll(), 0);
	drawn();
	EXPECT_EQ(browser->scrollOffset(), 0);
	EXPECT_EQ(browser->tileAt(middleOf({1, 2})), (Place{1, 2}));
}

TEST_F(TileBrowserTest, ASectionsTitleCoversTheTilesUnderIt)
{
	showEight();
	const double viewTop = 320 - 42;
	browser->scrolled({100, 100}, {0, -80});
	EXPECT_FALSE(browser->tileAt({60, viewTop - 5}).has_value());
	EXPECT_EQ(browser->tileAt({60, viewTop - 35}), (Place{0, 0}));
	const std::vector<DrawRecord> records = drawn();
	const auto title = std::find_if(records.begin(), records.end(), [](const DrawRecord& r) { return r.text == "Mine"; });
	ASSERT_NE(title, records.end());
	EXPECT_LT(title->points[0].y, viewTop);
	EXPECT_GT(title->points[0].y, viewTop - 28);
	// The titles come after the tiles, so they cover them.
	EXPECT_TRUE(std::none_of(title, records.end(), [](const DrawRecord& r) { return r.text.starts_with("Tile"); }));
	// Under the search field there is no tile.
	EXPECT_FALSE(browser->tileAt({60, viewTop + 5}).has_value());
}

TEST_F(TileBrowserTest, ALongNameLosesItsMiddle)
{
	browser->setSections({{"Mine", {item(0, "A very long name of a preset that nobody could read in a tile \xC3\xA9nd")}}});
	const std::vector<DrawRecord> records = drawn();
	const auto name = std::find_if(records.begin(), records.end(), [](const DrawRecord& r) { return r.text.starts_with("A very"); });
	ASSERT_NE(name, records.end());
	EXPECT_NE(name->text.find("\xE2\x80\xA6"), std::string::npos);
	EXPECT_TRUE(name->text.ends_with("\xC3\xA9nd"));
	RecordingDrawKit kit;
	EXPECT_LE(kit.textSize(name->text).x, 168);
	browser->mouseMoved({middleOf({0, 0}), {}, 1});
	EXPECT_EQ(browser->toolTip(), "A very long name of a preset that nobody could read in a tile \xC3\xA9nd");
}

TEST_F(TileBrowserTest, PicturesAreReadOnceAndOnlyForShownTiles)
{
	std::vector<TileItem> items;
	for (std::size_t i = 0; i < 40; ++i) {
		items.push_back(item(i, "P" + std::to_string(i), "", "p" + std::to_string(i) + ".png"));
	}
	browser->setSections({{"Mine", items}});
	EXPECT_EQ(files.imageCount(), 0u);
	EXPECT_TRUE(waitUntil([&] { return drawnImage() == 200; }));
	EXPECT_TRUE(waitUntil([&] { return files.imageCount() >= 4; }));
	drawn();
	std::this_thread::sleep_for(std::chrono::milliseconds(30));
	EXPECT_LE(files.imageCount(), 6u);
	// New tiles read their files again, since a file may have changed.
	const std::size_t before = files.imageCount();
	browser->setSections({{"Mine", {items[0]}}});
	EXPECT_TRUE(waitUntil([&] { return drawnImage() == 200; }));
	EXPECT_EQ(files.imageCount(), before + 1);
}

TEST_F(TileBrowserTest, AnUnreadableFileIsNotTriedAgain)
{
	browser->setSections({{"Mine", {item(0, "A", "", "broken.png"), item(1, "B", "", "throws.png"), item(2, "C", "", "good.png")}}});
	EXPECT_TRUE(waitUntil([&] { return drawnImage() == 200; }));
	for (int i = 0; i < 5; ++i) {
		drawn();
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	EXPECT_EQ(files.imageCount(), 3u);
}

TEST_F(TileBrowserTest, AMoviePlaysUnderThePointer)
{
	browser->setSections({{"Mine", {item(0, "A", "", "a.png", "a.mov"), item(1, "B")}}});
	EXPECT_TRUE(waitUntil([&] { return drawnImage() == 200; }));
	EXPECT_EQ(files.frames, 0);
	browser->mouseMoved({middleOf({0, 0}), {}, 1});
	EXPECT_EQ(browser->playing(), (Place{0, 0}));
	EXPECT_TRUE(waitUntil([&] { return drawnImage() == 77; }));
	// It goes past its length of 0.2 seconds and starts again.
	EXPECT_TRUE(waitUntil([&] { return files.frames > 6; }));
	EXPECT_LT(files.latest, 0.2);
	browser->mouseMoved({middleOf({0, 1}), {}, 1});
	EXPECT_TRUE(waitUntil([&] { return files.open == 0; }));
	EXPECT_EQ(drawnImage(), 200);
	browser->mouseMoved({middleOf({0, 0}), {}, 1});
	EXPECT_TRUE(waitUntil([&] { return files.open == 1; }));
	browser->mouseExited();
	EXPECT_FALSE(browser->playing().has_value());
	EXPECT_TRUE(waitUntil([&] { return files.open == 0; }));
}

TEST_F(TileBrowserTest, ATileWithoutAPictureShowsItsMoviesFirstFrame)
{
	browser->setSections({{"Mine", {item(0, "A", "", {}, "a.mov")}}});
	EXPECT_TRUE(waitUntil([&] { return drawnImage() == 77; }));
	EXPECT_EQ(files.frames, 1);
	EXPECT_EQ(files.open, 0);
}

TEST_F(TileBrowserTest, StopEndsTheThread)
{
	browser->setSections({{"Mine", {item(0, "A", "", "a.png", "a.mov")}}});
	browser->mouseMoved({middleOf({0, 0}), {}, 1});
	EXPECT_TRUE(waitUntil([&] { return files.frames > 0; }));
	browser->stop();
	EXPECT_EQ(files.open, 0);
	const int frames = files.frames;
	const std::size_t images = files.imageCount();
	browser->setSections({{"Mine", {item(0, "A", "", "b.png", "b.mov")}}});
	browser->mouseMoved({middleOf({0, 0}), {}, 1});
	drawn();
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	EXPECT_EQ(files.frames, frames);
	EXPECT_EQ(files.imageCount(), images);
}

TEST_F(TileBrowserTest, TellsWhenItLeavesItsWindow)
{
	int left = 0;
	browser->onLeftWindow = [&] { ++left; };
	browser->movedToWindow(false);
	EXPECT_EQ(left, 0);
	browser->movedToWindow(true);
	EXPECT_TRUE(browser->inWindow());
	EXPECT_EQ(left, 0);
	browser->movedToWindow(false);
	EXPECT_EQ(left, 1);
}
