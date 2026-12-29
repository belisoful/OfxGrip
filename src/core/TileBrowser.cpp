// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/TileBrowser.hpp>

#include <ofxgrip/core/TextSearch.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// In points.
constexpr double kPictureWidth = 160;
constexpr double kPictureHeight = 90;
constexpr double kRing = 4;
constexpr double kNameHeight = 22;
constexpr double kTileWidth = kPictureWidth + 2 * kRing;
constexpr double kTileHeight = kPictureHeight + 2 * kRing + kNameHeight;
constexpr double kGap = 12;
constexpr double kTitleHeight = 28;
constexpr double kSearchHeight = 42;
constexpr double kSearchInset = 10;
constexpr double kBarWidth = 6;
constexpr double kBarReach = 12;
constexpr double kLeastKnob = 24;

// Pictures are read for a display with two pixels a point.
constexpr int kLongestSide = 320;
constexpr std::size_t kMostPictures = 128;
constexpr std::chrono::milliseconds kFrameTime{66};

OverlayColor withAlpha(OverlayColor color, float alpha)
{
	color.a *= alpha;
	return color;
}

bool within(const RectD& r, const Point2D& p) noexcept
{
	return p.x >= r.x1 && p.x < r.x2 && p.y >= r.y1 && p.y < r.y2;
}

void outline(DrawKit& kit, const RectD& r)
{
	kit.lineLoop({{r.x1, r.y1}, {r.x2, r.y1}, {r.x2, r.y2}, {r.x1, r.y2}});
}

/*! Whether a byte starts a character of a UTF-8 text. */
bool startsCharacter(char byte) noexcept
{
	return (static_cast<unsigned char>(byte) & 0xC0) != 0x80;
}

/*! The text with its middle left out, so that it fits a width. */
std::string shortened(DrawKit& kit, const std::string& text, double width)
{
	if (kit.textSize(text).x <= width) {
		return text;
	}
	std::vector<std::size_t> starts;
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (startsCharacter(text[i])) {
			starts.push_back(i);
		}
	}
	const auto keeping = [&](std::size_t count) {
		const std::size_t front = (count + 1) / 2;
		const std::size_t back = count / 2;
		return text.substr(0, starts[front]) + "\xE2\x80\xA6" + (back > 0 ? text.substr(starts[starts.size() - back]) : std::string());
	};
	std::size_t fits = 0;
	std::size_t tooLong = starts.size();
	while (fits + 1 < tooLong) {
		const std::size_t middle = (fits + tooLong) / 2;
		(kit.textSize(keeping(middle)).x <= width ? fits : tooLong) = middle;
	}
	return starts.empty() ? text : keeping(fits);
}

void appendCharacter(std::string& out, int character)
{
	const auto c = static_cast<unsigned>(character);
	if (c < 0x80) {
		out += static_cast<char>(c);
	} else if (c < 0x800) {
		out += static_cast<char>(0xC0 | c >> 6);
		out += static_cast<char>(0x80 | (c & 0x3F));
	} else {
		out += static_cast<char>(0xE0 | c >> 12);
		out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
		out += static_cast<char>(0x80 | (c & 0x3F));
	}
}

/*! Whether a key symbol is a character that types: no control character, no key symbol of OpenFX or of
    macOS, and no half of a surrogate pair. */
bool types(int symbol) noexcept
{
	return symbol >= 0x20 && symbol != 0x7F && (symbol < 0xD800 || (symbol >= 0xF900 && symbol < 0xFF00));
}

}  // namespace

std::vector<TileSection> matchingSections(const std::vector<TileSection>& sections, std::string_view search)
{
	std::vector<TileSection> out;
	for (const TileSection& section : sections) {
		TileSection kept{section.title, {}};
		for (const TileItem& item : section.items) {
			if (!item.name.empty() && (textContains(item.name, search) || textContains(item.keywords, search))) {
				kept.items.push_back(item);
			}
		}
		if (!kept.items.empty()) {
			out.push_back(std::move(kept));
		}
	}
	return out;
}

// ---- The loader ---------------------------------------------------------------------------------

/*! Reads the pictures and plays the movie, on a thread that starts with the first request. */
class TileBrowser::Loader {
public:
	/*! A picture of an item: its image file, or the first frame of its movie. */
	struct Source {
		std::filesystem::path file;
		bool movie{false};
		auto operator<=>(const Source&) const = default;
	};
	using Picture = std::shared_ptr<const ImageBuffer>;

	Loader(TileMediaReader reader, std::function<void()> changed) : reader_(std::move(reader)), changed_(std::move(changed)) {}
	~Loader() { stop(); }
	Loader(const Loader&) = delete;
	Loader& operator=(const Loader&) = delete;

	/*! The picture, or null while it is read and when its file has none. */
	Picture picture(const Source& source)
	{
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			if (const auto known = pictures_.find(source); known != pictures_.end()) {
				return known->second;
			}
			if (stopping_) {
				return nullptr;
			}
			pictures_.emplace(source, nullptr);
			waiting_.push_back(source);
		}
		wake();
		return nullptr;
	}

	/*! Drops pictures that are not in use, once there are many. */
	void keep(const std::set<Source>& used)
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		if (pictures_.size() > kMostPictures) {
			std::erase_if(pictures_, [&](const auto& entry) { return !used.contains(entry.first); });
			std::erase_if(waiting_, [&](const Source& source) { return !used.contains(source); });
		}
	}

	void forgetPictures()
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		pictures_.clear();
		waiting_.clear();
		++generation_;
	}

	/*! Plays a movie in place of the one that plays. An empty path stops it. */
	void play(const std::filesystem::path& movie)
	{
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			if (movie == movie_ || (stopping_ && !movie.empty())) {
				return;
			}
			movie_ = movie;
			frame_.reset();
			++play_;
		}
		wake();
	}

	/*! The frame that plays, or null before the first one. */
	Picture frame() const
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		return frame_;
	}

	void stop()
	{
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			stopping_ = true;
			movie_.clear();
			frame_.reset();
		}
		wake_.notify_all();
		if (thread_.joinable()) {
			thread_.join();
		}
	}

private:
	using Clock = std::chrono::steady_clock;

	/*! Only the window thread starts and ends the thread. */
	void wake()
	{
		if (!thread_.joinable()) {
			thread_ = std::thread([this] { run(); });
		}
		wake_.notify_all();
	}

	/*! A reader's fault must not end the host's process. */
	template <typename Read>
	static auto guarded(const Read& read) -> decltype(read())
	{
		try {
			return read();
		} catch (...) {
			return {};
		}
	}

	static Picture shared(std::optional<ImageBuffer> image) { return image ? std::make_shared<const ImageBuffer>(std::move(*image)) : nullptr; }

	Picture read(const Source& source) const
	{
		return guarded([&]() -> Picture {
			if (!source.movie) {
				return shared(reader_.readImage(source.file, kLongestSide));
			}
			const std::unique_ptr<MovieReader> movie = reader_.openMovie(source.file, kLongestSide);
			return movie != nullptr ? shared(movie->pictureAt(0)) : nullptr;
		});
	}

	void run()
	{
		std::unique_ptr<MovieReader> movie;
		std::uint64_t opened = 0;
		Clock::time_point started;
		Clock::time_point due;
		std::unique_lock<std::mutex> lock(mutex_);
		while (!stopping_) {
			if (opened != play_) {
				opened = play_;
				const std::filesystem::path file = movie_;
				lock.unlock();
				movie.reset();
				if (!file.empty()) {
					movie = guarded([&] { return reader_.openMovie(file, kLongestSide); });
				}
				started = due = Clock::now();
				lock.lock();
			} else if (movie != nullptr && Clock::now() >= due) {
				lock.unlock();
				const double length = movie->duration();
				const double elapsed = std::chrono::duration<double>(Clock::now() - started).count();
				Picture shown = guarded([&]() -> Picture { return shared(movie->pictureAt(length > 0 ? std::fmod(elapsed, length) : elapsed)); });
				if (shown == nullptr) {
					movie.reset();
				}
				due = Clock::now() + kFrameTime;
				lock.lock();
				// The last frame stays when the movie breaks off.
				if (opened == play_ && shown != nullptr) {
					frame_ = std::move(shown);
					announce(lock);
				}
			} else if (!waiting_.empty()) {
				const Source source = waiting_.front();
				waiting_.pop_front();
				const std::uint64_t generation = generation_;
				lock.unlock();
				Picture made = read(source);
				lock.lock();
				const auto place = pictures_.find(source);
				if (generation == generation_ && place != pictures_.end() && made != nullptr) {
					place->second = std::move(made);
					announce(lock);
				}
			} else if (movie != nullptr) {
				wake_.wait_until(lock, due);
			} else {
				wake_.wait(lock);
			}
		}
	}

	void announce(std::unique_lock<std::mutex>& lock)
	{
		lock.unlock();
		changed_();
		lock.lock();
	}

	const TileMediaReader reader_;
	const std::function<void()> changed_;
	mutable std::mutex mutex_;
	std::condition_variable wake_;
	bool stopping_{false};
	/*! Null for a picture that is not read yet, or whose file has none. */
	std::map<Source, Picture> pictures_;
	std::deque<Source> waiting_;
	std::uint64_t generation_{0};
	std::filesystem::path movie_;
	/*! Counts the calls that changed the movie. */
	std::uint64_t play_{0};
	Picture frame_;
	std::thread thread_;
};

namespace {

/*! The file of an item's picture, and whether it is a movie. */
std::pair<std::filesystem::path, bool> pictureSource(const TileItem& item)
{
	return item.picture.empty() ? std::pair{item.movie, true} : std::pair{item.picture, false};
}

}  // namespace

// ---- The browser --------------------------------------------------------------------------------

TileBrowser::TileBrowser(TileMediaReader reader)
{
	// The loader's thread holds no strong reference: the browser must end on the window thread.
	const auto redrawPosted = std::make_shared<std::atomic<bool>>(false);
	loader_ = std::make_shared<Loader>(std::move(reader), [this, redrawPosted] {
		if (redrawPosted->exchange(true)) {
			return;
		}
		// The destructor joins the thread first, so the browser exists here.
		const bool posted = postToWindowThread([weak = weak_from_this(), redrawPosted] {
			redrawPosted->store(false);
			if (const std::shared_ptr<TileBrowser> browser = weak.lock()) {
				browser->redraw();
			}
		});
		if (!posted) {
			redrawPosted->store(false);
		}
	});
}

TileBrowser::~TileBrowser()
{
	loader_->stop();
}

void TileBrowser::stop()
{
	hovered_.reset();
	loader_->stop();
}

void TileBrowser::setSections(std::vector<TileSection> sections)
{
	all_ = std::move(sections);
	loader_->forgetPictures();
	rebuild();
}

void TileBrowser::setSearchText(std::string text)
{
	if (text == search_) {
		return;
	}
	search_ = std::move(text);
	scroll_ = 0;
	rebuild();
}

void TileBrowser::rebuild()
{
	hover(std::nullopt);
	barGrip_.reset();
	shown_ = matchingSections(all_, search_);
	scroll_ = std::clamp(scroll_, 0.0, maximumScroll());
	markSelected();
	redraw();
}

void TileBrowser::setSelectedName(std::string name)
{
	if (name == selectedName_) {
		return;
	}
	selectedName_ = std::move(name);
	markSelected();
	redraw();
}

void TileBrowser::markSelected()
{
	selected_.reset();
	for (std::size_t section = 0; section < shown_.size() && !selected_; ++section) {
		const std::vector<TileItem>& items = shown_[section].items;
		const auto found = std::find_if(items.begin(), items.end(), [&](const TileItem& item) { return item.name == selectedName_; });
		if (found != items.end()) {
			selected_ = Place{section, static_cast<std::size_t>(found - items.begin())};
		}
	}
}

void TileBrowser::pick(const Place& place)
{
	// Two tiles may share a name, so the mark goes on the picked one.
	const TileItem item = itemAt(place);
	selected_ = place;
	selectedName_ = item.name;
	reveal(place);
	redraw();
	// The handler may replace itself or the tiles.
	if (const std::function<void(const TileItem&)> handler = onPick) {
		handler(item);
	}
}

void TileBrowser::hover(std::optional<Place> place)
{
	if (place == hovered_) {
		return;
	}
	hovered_ = place;
	loader_->play(place ? itemAt(*place).movie : std::filesystem::path());
	redraw();
}

// ---- Geometry -----------------------------------------------------------------------------------

std::size_t TileBrowser::columns() const noexcept
{
	const double fitting = std::floor((size().width - kGap) / (kTileWidth + kGap));
	return fitting > 1 ? static_cast<std::size_t>(fitting) : 1;
}

double TileBrowser::sectionTop(std::size_t section) const noexcept
{
	double top = 0;
	for (std::size_t i = 0; i < section; ++i) {
		const std::size_t rows = (shown_[i].items.size() + columns() - 1) / columns();
		top += kTitleHeight + kGap + static_cast<double>(rows) * (kTileHeight + kGap);
	}
	return top;
}

double TileBrowser::tileTop(const Place& place) const noexcept
{
	return sectionTop(place.section) + kTitleHeight + kGap + static_cast<double>(place.item / columns()) * (kTileHeight + kGap);
}

double TileBrowser::viewportTop() const noexcept
{
	return std::max(0.0, size().height - kSearchHeight);
}

double TileBrowser::maximumScroll() const noexcept
{
	return std::max(0.0, contentHeight() - viewportTop());
}

RectD TileBrowser::pictureBounds(const Place& place) const noexcept
{
	const double left = kGap + static_cast<double>(place.item % columns()) * (kTileWidth + kGap) + kRing;
	const double top = viewportTop() - (tileTop(place) - scroll_) - kRing;
	return {left, top - kPictureHeight, left + kPictureWidth, top};
}

/*! The top of a title in the view: at its place, or held at the top until the next section pushes it out. */
double TileBrowser::titleTop(std::size_t section) const noexcept
{
	const double top = viewportTop();
	const double natural = top - (sectionTop(section) - scroll_);
	const double end = top - (sectionTop(section + 1) - scroll_);
	return std::max(std::min(natural, top), end + kTitleHeight);
}

std::optional<TileBrowser::Place> TileBrowser::tileAt(const Point2D& position) const noexcept
{
	if (position.y >= viewportTop() || position.y < 0) {
		return std::nullopt;
	}
	for (std::size_t section = 0; section < shown_.size(); ++section) {
		const double title = titleTop(section);
		if (position.y < title && position.y >= title - kTitleHeight) {
			return std::nullopt;
		}
	}
	for (std::size_t section = 0; section < shown_.size(); ++section) {
		for (std::size_t item = 0; item < shown_[section].items.size(); ++item) {
			const RectD picture = pictureBounds({section, item});
			if (within({picture.x1 - kRing, picture.y1 - kRing - kNameHeight, picture.x2 + kRing, picture.y2 + kRing}, position)) {
				return Place{section, item};
			}
		}
	}
	return std::nullopt;
}

RectD TileBrowser::scrollBarBounds() const noexcept
{
	const double most = maximumScroll();
	const double height = viewportTop();
	if (most <= 0 || height <= kLeastKnob) {
		return {};
	}
	const double knob = std::max(kLeastKnob, height * height / contentHeight());
	const double top = height - scroll_ / most * (height - knob);
	return {size().width - kBarWidth - 2, top - knob, size().width - 2, top};
}

RectD TileBrowser::clearButtonBounds() const noexcept
{
	const double right = size().width - kSearchInset;
	return {right - 22, size().height - kSearchHeight + kSearchInset, right, size().height - kSearchInset};
}

void TileBrowser::scrollTo(double offset)
{
	const double place = std::clamp(offset, 0.0, maximumScroll());
	if (place != scroll_) {
		scroll_ = place;
		redraw();
	}
}

void TileBrowser::reveal(const Place& place)
{
	const double top = tileTop(place);
	// The section's title covers what lies directly under the search field.
	const double highest = top - kTitleHeight - kGap;
	const double lowest = top + kTileHeight + kGap - viewportTop();
	scrollTo(scroll_ > highest ? highest : std::max(scroll_, std::min(lowest, highest)));
}

// ---- Drawing ------------------------------------------------------------------------------------

void TileBrowser::draw(DrawKit& kit)
{
	// The view may have grown.
	scroll_ = std::clamp(scroll_, 0.0, maximumScroll());
	kit.setStipple(OverlayStipple::Solid);
	std::set<Loader::Source> used;
	for (std::size_t section = 0; section < shown_.size(); ++section) {
		for (std::size_t item = 0; item < shown_[section].items.size(); ++item) {
			const RectD picture = pictureBounds({section, item});
			if (picture.y1 - kNameHeight > viewportTop() || picture.y2 < 0) {
				continue;
			}
			const auto [file, movie] = pictureSource(shown_[section].items[item]);
			used.insert({file, movie});
			drawTile(kit, {section, item});
		}
	}
	loader_->keep(used);
	drawTitles(kit);
	drawSearchField(kit);
	drawScrollBar(kit);
}

void TileBrowser::drawTile(DrawKit& kit, const Place& place)
{
	const TileItem& item = itemAt(place);
	const RectD area = pictureBounds(place);
	const Point2D middle{(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
	kit.setColor(withAlpha(kit.standardColor(OverlayColorRole::Text), 0.08f));
	kit.rectangle({area.x1, area.y1}, {area.x2, area.y2});

	Loader::Picture picture = hovered_ == place ? loader_->frame() : nullptr;
	if (const auto [file, movie] = pictureSource(item); picture == nullptr && !file.empty()) {
		picture = loader_->picture({file, movie});
	}
	if (picture != nullptr) {
		const double width = picture->desc().bounds.width();
		const double height = picture->desc().bounds.height();
		const double scale = std::min(kPictureWidth / width, kPictureHeight / height);
		const Point2D half{width * scale / 2, height * scale / 2};
		kit.image(picture->view(), {middle.x - half.x, middle.y - half.y}, {middle.x + half.x, middle.y + half.y});
	} else {
		// Three sliders.
		kit.setColor(withAlpha(kit.standardColor(OverlayColorRole::Text), 0.35f));
		kit.setLineWidth(2);
		constexpr double reach = 16;
		constexpr double step = 11;
		constexpr double knob = 4;
		const double places[] = {-7, 8, -1};
		for (int row = -1; row <= 1; ++row) {
			const double y = middle.y + row * step;
			const double x = middle.x + places[row + 1];
			kit.lines({{middle.x - reach, y}, {x - knob, y}, {x + knob, y}, {middle.x + reach, y}});
			kit.ellipse({x - knob, y - knob}, {x + knob, y + knob});
		}
	}
	if (selected_ == place) {
		kit.setColor(kit.standardColor(OverlayColorRole::Selected));
		kit.setLineWidth(static_cast<float>(kRing / 2));
		outline(kit, {area.x1 - kRing / 2, area.y1 - kRing / 2, area.x2 + kRing / 2, area.y2 + kRing / 2});
	}
	kit.setColor(kit.standardColor(OverlayColorRole::Text));
	kit.text(shortened(kit, item.name, kTileWidth), {middle.x, area.y1 - kRing - kNameHeight / 2}, OverlayTextAlign::Center);
}

void TileBrowser::drawTitles(DrawKit& kit)
{
	for (std::size_t section = 0; section < shown_.size(); ++section) {
		const double top = titleTop(section);
		if (top <= 0 || top - kTitleHeight >= viewportTop()) {
			continue;
		}
		kit.setColor(kit.standardColor(OverlayColorRole::Background));
		kit.rectangle({0, top - kTitleHeight}, {size().width, top});
		const std::string title = shortened(kit, shown_[section].title, size().width - 2 * kGap);
		kit.setColor(kit.standardColor(OverlayColorRole::Text));
		kit.text(title, {kGap, top - (kTitleHeight + kit.textSize(title).y) / 2}, OverlayTextAlign::LeftBottom);
		kit.setColor(withAlpha(kit.standardColor(OverlayColorRole::Text), 0.2f));
		kit.setLineWidth(1);
		kit.lines({{kGap, top - kTitleHeight + 0.5}, {size().width - kGap, top - kTitleHeight + 0.5}});
	}
}

void TileBrowser::drawSearchField(DrawKit& kit)
{
	const double height = size().height;
	const double width = size().width;
	kit.setColor(kit.standardColor(OverlayColorRole::Background));
	kit.rectangle({0, height - kSearchHeight}, {width, height});
	const RectD field{kSearchInset, height - kSearchHeight + kSearchInset, std::max(kSearchInset, width - kSearchInset), height - kSearchInset};
	const OverlayColor text = kit.standardColor(OverlayColorRole::Text);
	kit.setColor(withAlpha(text, 0.08f));
	kit.rectangle({field.x1, field.y1}, {field.x2, field.y2});
	kit.setColor(withAlpha(text, 0.3f));
	kit.setLineWidth(1);
	outline(kit, field);
	const double middle = (field.y1 + field.y2) / 2;
	// The magnifying glass.
	kit.setColor(withAlpha(text, 0.5f));
	kit.ellipse({field.x1 + 7, middle - 2}, {field.x1 + 15, middle + 6});
	kit.lines({{field.x1 + 14, middle - 1}, {field.x1 + 18, middle - 5}});
	const double left = field.x1 + 24;
	const auto textLine = [&](const std::string& line) { kit.text(line, {left, middle - kit.textSize(line).y / 2}, OverlayTextAlign::LeftBottom); };
	if (search_.empty()) {
		textLine("Search");
		return;
	}
	const RectD clear = clearButtonBounds();
	const std::string line = shortened(kit, search_, std::max(0.0, clear.x1 - left - 4));
	kit.setColor(text);
	textLine(line);
	const double caret = left + kit.textSize(line).x + 1.5;
	kit.lines({{caret, middle - 6}, {caret, middle + 6}});
	const Point2D cross{(clear.x1 + clear.x2) / 2, (clear.y1 + clear.y2) / 2};
	kit.lines({{cross.x - 4, cross.y - 4}, {cross.x + 4, cross.y + 4}, {cross.x - 4, cross.y + 4}, {cross.x + 4, cross.y - 4}});
}

void TileBrowser::drawScrollBar(DrawKit& kit)
{
	const RectD bar = scrollBarBounds();
	if (!bar.empty()) {
		kit.setColor(withAlpha(kit.standardColor(OverlayColorRole::Text), barGrip_ ? 0.6f : 0.35f));
		kit.rectangle({bar.x1, bar.y1}, {bar.x2, bar.y2});
	}
}

// ---- Events -------------------------------------------------------------------------------------

void TileBrowser::mouseDown(const ViewMouse& mouse)
{
	const Point2D& at = mouse.position;
	if (!search_.empty() && within(clearButtonBounds(), at)) {
		setSearchText({});
		return;
	}
	if (const RectD bar = scrollBarBounds(); !bar.empty() && at.x >= size().width - kBarReach && at.y < viewportTop()) {
		// A press beside the knob brings its middle there.
		barGrip_ = at.y >= bar.y1 && at.y < bar.y2 ? bar.y2 - at.y : bar.height() / 2;
		hover(std::nullopt);
		mouseDragged(mouse);
		redraw();
		return;
	}
	if (const std::optional<Place> place = tileAt(at)) {
		pick(*place);
	}
}

void TileBrowser::mouseDragged(const ViewMouse& mouse)
{
	const RectD bar = scrollBarBounds();
	if (!barGrip_ || bar.empty()) {
		return;
	}
	const double range = viewportTop() - bar.height();
	const double top = mouse.position.y + *barGrip_;
	scrollTo(range > 0 ? (viewportTop() - top) / range * maximumScroll() : 0);
}

void TileBrowser::mouseUp(const ViewMouse&)
{
	if (barGrip_) {
		barGrip_.reset();
		redraw();
	}
}

void TileBrowser::mouseMoved(const ViewMouse& mouse)
{
	hover(tileAt(mouse.position));
}

void TileBrowser::mouseExited()
{
	hover(std::nullopt);
}

bool TileBrowser::scrolled(const Point2D& position, const Point2D& distance)
{
	scrollTo(scroll_ - distance.y);
	hover(tileAt(position));
	return true;
}

bool TileBrowser::moveSelection(int keySymbol)
{
	if (shown_.empty()) {
		return true;
	}
	if (!selected_) {
		pick({0, 0});
		return true;
	}
	const Place from = *selected_;
	const std::size_t count = shown_[from.section].items.size();
	const std::size_t across = columns();
	Place to = from;
	switch (keySymbol) {
	case kOverlayKeyLeft:
		if (from.item > 0) {
			--to.item;
		} else if (from.section > 0) {
			to = {from.section - 1, shown_[from.section - 1].items.size() - 1};
		}
		break;
	case kOverlayKeyRight:
		if (from.item + 1 < count) {
			++to.item;
		} else if (from.section + 1 < shown_.size()) {
			to = {from.section + 1, 0};
		}
		break;
	case kOverlayKeyUp:
		if (from.item >= across) {
			to.item -= across;
		} else if (from.section > 0) {
			const std::size_t above = shown_[from.section - 1].items.size();
			to = {from.section - 1, std::min(above - 1, (above - 1) / across * across + from.item)};
		}
		break;
	default:
		if (from.item / across < (count - 1) / across) {
			to.item = std::min(count - 1, from.item + across);
		} else if (from.section + 1 < shown_.size()) {
			to = {from.section + 1, std::min(shown_[from.section + 1].items.size() - 1, from.item % across)};
		}
		break;
	}
	if (to != from) {
		pick(to);
	}
	return true;
}

bool TileBrowser::keyDown(int keySymbol, OverlayModifiers modifiers)
{
	// Control and Alt together are AltGr, which types.
	if (modifiers.has(OverlayModifier::Command) || modifiers.has(OverlayModifier::Control) != modifiers.has(OverlayModifier::Alt)) {
		return false;
	}
	if (overlayIsDeleteKey(keySymbol)) {
		std::string text = search_;
		while (!text.empty() && !startsCharacter(text.back())) {
			text.pop_back();
		}
		if (!text.empty()) {
			text.pop_back();
		}
		setSearchText(std::move(text));
		return true;
	}
	switch (keySymbol) {
	case kOverlayKeyEscape:
		if (search_.empty()) {
			return false;
		}
		setSearchText({});
		return true;
	case kOverlayKeyLeft:
	case kOverlayKeyRight:
	case kOverlayKeyUp:
	case kOverlayKeyDown: return moveSelection(keySymbol);
	case kOverlayKeyHome: scrollTo(0); return true;
	case kOverlayKeyEnd: scrollTo(maximumScroll()); return true;
	case kOverlayKeyPageUp: scrollTo(scroll_ - (viewportTop() - kTitleHeight)); return true;
	case kOverlayKeyPageDown: scrollTo(scroll_ + (viewportTop() - kTitleHeight)); return true;
	default: break;
	}
	if (!types(keySymbol)) {
		return false;
	}
	std::string text = search_;
	appendCharacter(text, keySymbol);
	setSearchText(std::move(text));
	return true;
}

std::string TileBrowser::toolTip() const
{
	return hovered_ ? itemAt(*hovered_).name : std::string();
}

void TileBrowser::movedToWindow(bool inWindow)
{
	const bool left = inWindow_ && !inWindow;
	inWindow_ = inWindow;
	if (!left) {
		return;
	}
	hover(std::nullopt);
	// The handler may replace itself.
	if (const std::function<void()> handler = onLeftWindow) {
		handler();
	}
}

OFXGRIP_NAMESPACE_END
