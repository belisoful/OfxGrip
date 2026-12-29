// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Loads the AEGrip sample from its bundle and drives it through the mini host, as a host would.
#include "../ofx/PixelRig.hpp"

#include <ofxgrip/minihost/BundleLoader.hpp>

#include <algorithm>
#include <cmath>

using namespace ofxgrip;
using namespace ofxgrip::minihost;
using ofxgrip::testing::expectPixel;
using ofxgrip::testing::gpuHost;
using ofxgrip::testing::onEveryApi;
using ofxgrip::testing::paint;
using ofxgrip::testing::Pixel;

namespace {

constexpr int kColumns = 48;
constexpr int kRows = 32;
constexpr RectI kFrame{0, 0, kColumns, kRows};

/*! Premultiplied color with every channel and the alpha in motion. `y` counts up. */
Pixel picture(double x, double y)
{
	const double a = 0.25 + 0.75 * std::fmod(x * 3 + y, 20) / 20;
	return {static_cast<float>(x / 48 * a), static_cast<float>(y / 32 * a), static_cast<float>(std::fmod(x + y, 16) / 16 * a), static_cast<float>(a)};
}

/*! The blur written once more, straight from its description. A matte's alpha rises to the right. */
Pixel expected(int x, int y, double radius, bool hasMatte, double edge = 0.2, double curve = 1)
{
	const auto texel = [](int tx, int ty) { return tx < 0 || ty < 0 || tx >= kColumns || ty >= kRows ? Pixel{} : picture(tx + 0.5, ty + 0.5); };
	std::array<double, 4> sum{};
	double total = 0;
	for (int dy = -4; dy <= 4; ++dy) {
		for (int dx = -4; dx <= 4; ++dx) {
			if (dx * dx + dy * dy > 16) {
				continue;
			}
			const auto step = [&](int d) { return static_cast<int>(std::round(d * radius / 4)); };
			const double weight = 1 + (edge - 1) * std::pow(std::sqrt(dx * dx + dy * dy) / 4, curve);
			const Pixel color = texel(x + step(dx), y + step(dy));
			for (std::size_t c = 0; c < 4; ++c) {
				sum[c] += color[c] * weight;
			}
			total += weight;
		}
	}
	const Pixel own = texel(x, y);
	const double mix = !hasMatte ? 1.0 : x < 0 || y < 0 || x >= kColumns || y >= kRows ? 0.0 : (x + 0.5) / kColumns;
	Pixel out;
	for (std::size_t c = 0; c < 4; ++c) {
		out[c] = static_cast<float>(own[c] + (sum[c] / total - own[c]) * mix);
	}
	return out;
}

class Soften : public ::testing::Test {
protected:
	void SetUp() override
	{
		const Error e = bundle_.open(OFXGRIP_SOFTEN_BUNDLE);
		ASSERT_TRUE(e.ok()) << e.describe();
		ASSERT_EQ(bundle_.pluginCount(), 1);
	}
	void start(const HostOptions& options = gpuHost())
	{
		host_ = std::make_unique<MiniHost>(options);
		bundle_.setHost(host_->ofxHost());
		ASSERT_EQ(host_->load(bundle_.plugin(0), OFXGRIP_SOFTEN_BUNDLE), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		EXPECT_EQ(host_->contextProblems(), std::vector<std::string>{});
		project_.width = kColumns;
		project_.height = kRows;
		open();
	}
	void open(const std::function<void(minihost::ParamSet&)>& restore = {})
	{
		std::unique_ptr<Instance> opened = host_->createInstance(kOfxImageEffectContextFilter, project_, {}, restore);
		ASSERT_NE(opened, nullptr);
		instance_ = std::move(opened);
		instance_->setInput("Source", paint([](int x, int y) { return picture(x + 0.5, y + 0.5); }, Components::RGBA, kFrame));
	}
	void connectMatte()
	{
		instance_->setInput("p2", paint([](int x, int) { return Pixel{0, 0, 0, static_cast<float>((x + 0.5) / kColumns)}; }, Components::RGBA, kFrame));
	}
	void TearDown() override
	{
		instance_.reset();
		if (host_) {
			host_->unload();
		}
		host_.reset();
	}

	Bundle bundle_;
	Project project_;
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

TEST_F(Soften, TheBundleExportsTheEffectsVersion)
{
	EXPECT_STREQ(bundle_.plugin(0)->pluginIdentifier, "com.belisoful.ofxgrip.soften");
	EXPECT_EQ(bundle_.plugin(0)->pluginVersionMajor, 1u);
	EXPECT_EQ(bundle_.plugin(0)->pluginVersionMinor, 0u);
}

TEST_F(Soften, EveryApiGivesTheDescribedBlur)
{
	start();
	instance_->setParam("p1", {6});
	RenderRequest request;
	request.window = {-6, -6, kColumns + 6, kRows + 6};
	for (const bool matte : {false, true}) {
		if (matte) {
			connectMatte();
		}
		int apis = 0;
		onEveryApi(
			*instance_,
			[&](const RenderResult& result) {
				++apis;
				for (int y = -6; y < kRows + 6; y += 3) {
					for (int x = -6; x < kColumns + 6; x += 3) {
						expectPixel(result, x, y, expected(x, y, 6, matte), 2e-3f);
					}
				}
			},
			request, GpuApi::OpenCL);
#if defined(__APPLE__)
		EXPECT_GE(apis, 3) << "the CPU, Metal, and the CPU for OpenCL";
#endif
	}
}

TEST_F(Soften, EveryHostProfileRendersIt)
{
	for (const HostOptions& options : {HostOptions::spec(), HostOptions::resolve21(), HostOptions::nuke(), HostOptions::natron()}) {
		SCOPED_TRACE(options.label);
		start(options);
		instance_->setParam("p1", {4});
		RenderRequest request;
		request.threads = 3;
		request.tileSize = 16;
		const RenderResult result = instance_->render(request);
		for (const auto& [x, y] : {std::pair{0, 0}, std::pair{24, 16}, std::pair{47, 31}}) {
			expectPixel(result, x, y, expected(x, y, 4, false), 2e-3f);
		}
		TearDown();
	}
}

TEST_F(Soften, TheOutputGrowsByTheRadiusAtEveryScale)
{
	start();
	RectD region;
	ASSERT_EQ(instance_->regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{-10, -10, kColumns + 10, kRows + 10}));
	ASSERT_EQ(instance_->regionOfDefinition(0, {0.5, 0.5}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{-10, -10, kColumns + 10, kRows + 10}));
	instance_->setParam("p1", {0});
	ASSERT_EQ(instance_->regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{0, 0, kColumns, kRows}));
}

TEST_F(Soften, TheCircleSetsTheRadius)
{
	start();
	ASSERT_EQ(instance_->overlayDraw(), kOfxStatOK);
	EXPECT_TRUE(std::any_of(instance_->drawCalls().begin(), instance_->drawCalls().end(), [](const DrawCall& call) { return call.op == "ellipse"; }));
	instance_->overlayPenDown({34, 16});
	instance_->overlayPenMotion({44, 16});
	instance_->overlayPenUp({44, 16});
	EXPECT_EQ(numericValue(*instance_, "p1"), std::vector<double>{20});
}

TEST_F(Soften, TheFalloffPanelOpensDragsAndSaves)
{
	start();
	const std::string before = stringValue(*instance_, "p3");
	// The rim's handle lies at the right end of the plot, at a weight of 0.2: 8 to 72 of 80 pixels high.
	const Point2D rim{8 + 192, 8 + 8 + 0.2 * 64};
	instance_->overlayPenDown(rim);
	instance_->overlayPenUp(rim);
	EXPECT_EQ(stringValue(*instance_, "p3"), before) << "the panel is closed";

	instance_->setParam("p3control", {1});
	ASSERT_EQ(instance_->instanceChanged("p3control"), kOfxStatOK);
	ASSERT_EQ(instance_->overlayDraw(), kOfxStatOK);
	EXPECT_TRUE(std::any_of(instance_->drawCalls().begin(), instance_->drawCalls().end(), [](const DrawCall& call) { return call.op == "rect" && call.points == std::vector<Point2D>{{8, 8}, {208, 88}}; }));
	const Point2D top{rim.x, 8 + 8 + 64};
	instance_->overlayPenDown(rim);
	instance_->overlayPenMotion(top);
	instance_->overlayPenUp(top);
	EXPECT_NE(stringValue(*instance_, "p3"), before);

	// A weight of 1 at the rim is a flat disk.
	instance_->setParam("p1", {6});
	expectPixel(instance_->render({}), 24, 16, expected(24, 16, 6, false, 1), 2e-3f);
	instance_->prepareToSave();
	open([this](minihost::ParamSet& params) { instance_->copySavedTo(params); });
	expectPixel(instance_->render({}), 24, 16, expected(24, 16, 6, false, 1), 2e-3f);

	// Two presses reset the handle.
	instance_->overlayPenDown(top);
	instance_->overlayPenUp(top);
	instance_->overlayPenDown(top);
	instance_->overlayPenUp(top);
	EXPECT_EQ(stringValue(*instance_, "p3"), before);
}
