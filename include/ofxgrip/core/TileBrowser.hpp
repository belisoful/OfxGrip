// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  TileBrowser.hpp
	@brief A searchable grid of tiles in titled sections, each with a picture and a movie that plays under
	       the pointer.

	Introduced in OfxGrip 0.5.0. The preset browser of the FxGrip adapter shows its presets with it.

	- a picture file → the picture, scaled down
	- no picture and a movie → the movie's first frame
	- neither, or a file the system cannot read → a drawing of sliders
	- the pointer over a tile with a movie → the movie plays without sound and starts again at its end

	A click picks a tile, and so do the arrow keys. Typing filters the tiles by name and keywords,
	Backspace removes a character, and Escape clears the search. The wheel, Page Up, Page Down, Home, End,
	and the bar at the right edge scroll. A section's title stays at the top while its tiles pass under it.

	Files are read on a thread of the browser's own. It ends with the browser, or at `stop`.
*/
#pragma once

#include <ofxgrip/core/MediaFile.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! One tile. Introduced in OfxGrip 0.5.0. */
struct TileItem {
	/*! The owner's number for the item. */
	std::size_t id{0};
	std::string name{};
	/*! More text the search looks in. */
	std::string keywords{};
	/*! The image and movie files. An empty path is none. */
	std::filesystem::path picture{};
	std::filesystem::path movie{};
	bool operator==(const TileItem&) const = default;
};

/*! A titled group of tiles. Introduced in OfxGrip 0.5.0. */
struct TileSection {
	std::string title{};
	std::vector<TileItem> items{};
	bool operator==(const TileSection&) const = default;
};

/*! The sections with only the items whose name or keywords contain the search, as `textContains` finds it.
    An item without a name and a section without items are left out. Introduced in OfxGrip 0.5.0. */
std::vector<TileSection> matchingSections(const std::vector<TileSection>& sections, std::string_view search);

/*! How a browser reads its files. Each function runs on the browser's thread. Introduced in
    OfxGrip 0.5.0. */
struct TileMediaReader {
	std::function<std::optional<ImageBuffer>(const std::filesystem::path& file, int longestSide)> readImage{&readImageFile};
	std::function<std::unique_ptr<MovieReader>(const std::filesystem::path& file, int longestSide)> openMovie{&openMovieFile};
};

/*! The browser. Hold it in a `std::shared_ptr`, as `makeContentView` takes it. Every method runs on the
    window thread. Introduced in OfxGrip 0.5.0. */
class TileBrowser final : public ViewContent, public std::enable_shared_from_this<TileBrowser> {
public:
	/*! The place of an item among the shown sections. */
	struct Place {
		std::size_t section{0};
		std::size_t item{0};
		bool operator==(const Place&) const = default;
	};

	explicit TileBrowser(TileMediaReader reader = {});
	~TileBrowser() override;

	/*! Replaces the tiles, and reads every file again. The search and the selected name stay. */
	void setSections(std::vector<TileSection> sections);
	/*! The sections the search leaves. */
	const std::vector<TileSection>& sections() const noexcept { return shown_; }

	const std::string& searchText() const noexcept { return search_; }
	void setSearchText(std::string text);

	/*! The name of the selected tile. The first shown tile with the name is marked. */
	const std::string& selectedName() const noexcept { return selectedName_; }
	void setSelectedName(std::string name);
	/*! The marked tile, when it is shown. */
	const std::optional<Place>& selected() const noexcept { return selected_; }

	/*! The user picked a tile. */
	std::function<void(const TileItem& item)> onPick;
	/*! The view left its window. Another content in the same window has that effect too. */
	std::function<void()> onLeftWindow;

	bool inWindow() const noexcept { return inWindow_; }

	/*! Ends the browser's thread. Tiles read no more files. */
	void stop();

	/*! The area of a tile's picture in the view. It can lie outside the view. */
	RectD pictureBounds(const Place& place) const noexcept;
	/*! The tile at a position, or none. The search field and the section titles cover the tiles. */
	std::optional<Place> tileAt(const Point2D& position) const noexcept;
	/*! How far the tiles are scrolled up, in points, and the most they can be. */
	double scrollOffset() const noexcept { return scroll_; }
	double maximumScroll() const noexcept;
	/*! The tile whose movie plays. */
	const std::optional<Place>& playing() const noexcept { return hovered_; }

	void draw(DrawKit& kit) override;
	void mouseDown(const ViewMouse& mouse) override;
	void mouseDragged(const ViewMouse& mouse) override;
	void mouseUp(const ViewMouse& mouse) override;
	void mouseMoved(const ViewMouse& mouse) override;
	void mouseExited() override;
	bool scrolled(const Point2D& position, const Point2D& distance) override;
	bool keyDown(int keySymbol, OverlayModifiers modifiers) override;
	std::string toolTip() const override;
	void movedToWindow(bool inWindow) override;

private:
	class Loader;

	void rebuild();
	void markSelected();
	void pick(const Place& place);
	void hover(std::optional<Place> place);
	void scrollTo(double offset);
	void reveal(const Place& place);
	bool moveSelection(int keySymbol);
	const TileItem& itemAt(const Place& place) const noexcept { return shown_[place.section].items[place.item]; }

	/*! Distances below count down from the top of the tiles' area. */
	std::size_t columns() const noexcept;
	double sectionTop(std::size_t section) const noexcept;
	double contentHeight() const noexcept { return sectionTop(shown_.size()); }
	double tileTop(const Place& place) const noexcept;
	double viewportTop() const noexcept;
	double titleTop(std::size_t section) const noexcept;
	RectD scrollBarBounds() const noexcept;
	RectD clearButtonBounds() const noexcept;

	void drawTile(DrawKit& kit, const Place& place);
	void drawTitles(DrawKit& kit);
	void drawSearchField(DrawKit& kit);
	void drawScrollBar(DrawKit& kit);

	std::vector<TileSection> all_;
	std::vector<TileSection> shown_;
	std::string search_;
	std::string selectedName_;
	std::optional<Place> selected_;
	std::optional<Place> hovered_;
	double scroll_{0};
	/*! The distance from the top of the scroll bar's knob to the pointer that drags it. */
	std::optional<double> barGrip_;
	bool inWindow_{false};
	std::shared_ptr<Loader> loader_;
};

OFXGRIP_NAMESPACE_END
