// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Fmm.hpp>

#include <gtest/gtest.h>

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace ofxgrip;

namespace {

std::vector<float> lcgCloud(std::uint32_t n, std::uint32_t seed, float span)
{
	std::vector<float> values(n);
	std::uint32_t state = seed;
	for (float& value : values) {
		state = state * 1664525u + 1013904223u;
		value = (static_cast<float>(state >> 8) / 16777216.0f - 0.5f) * span;
	}
	return values;
}

/*! Three coordinates drawn in turn from one LCG state, in [−1, 1). */
struct Cloud {
	std::vector<float> x;
	std::vector<float> y;
	std::vector<float> z;
};

Cloud interleavedCloud(std::uint32_t n, std::uint32_t seed)
{
	Cloud cloud{std::vector<float>(n), std::vector<float>(n), std::vector<float>(n)};
	std::uint32_t state = seed;
	const auto next = [&state] {
		state = state * 1664525u + 1013904223u;
		return static_cast<float>(state >> 9) / 4194304.0f - 1.0f;
	};
	for (std::uint32_t i = 0; i < n; ++i) {
		cloud.x[i] = next();
		cloud.y[i] = next();
		cloud.z[i] = next();
	}
	return cloud;
}

struct Field3 {
	std::vector<float> x;
	std::vector<float> y;
	std::vector<float> z;

	explicit Field3(std::size_t n) : x(n), y(n), z(n) {}
	bool operator==(const Field3& o) const
	{
		return std::memcmp(x.data(), o.x.data(), sizeof(float) * x.size()) == 0 &&
		       std::memcmp(y.data(), o.y.data(), sizeof(float) * y.size()) == 0 &&
		       std::memcmp(z.data(), o.z.data(), sizeof(float) * z.size()) == 0;
	}
};

double relativeL2(const Field3& a, const Field3& reference)
{
	double num = 0;
	double den = 0;
	for (std::size_t i = 0; i < a.x.size(); ++i) {
		const double dx = static_cast<double>(a.x[i]) - reference.x[i];
		const double dy = static_cast<double>(a.y[i]) - reference.y[i];
		const double dz = static_cast<double>(a.z[i]) - reference.z[i];
		num += dx * dx + dy * dy + dz * dz;
		den += static_cast<double>(reference.x[i]) * reference.x[i] +
		       static_cast<double>(reference.y[i]) * reference.y[i] +
		       static_cast<double>(reference.z[i]) * reference.z[i];
	}
	return std::sqrt(num / (den + 1e-30));
}

/*! A cloud of `n` unit sources spanning `span` per axis, from seeds `seed`, `seed + 1`, `seed + 2`. */
struct Bodies {
	std::vector<float> x;
	std::vector<float> y;
	std::vector<float> z;
	std::vector<float> s;
};

Bodies bodies(std::uint32_t n, std::uint32_t seed, float span)
{
	return {lcgCloud(n, seed, span), lcgCloud(n, seed + 1u, span), lcgCloud(n, seed + 2u, span),
	        std::vector<float>(n, 1.0f)};
}

Field3 adaptiveField(FmmWorkspace& workspace, const FmmParameters& parameters, const Bodies& sc)
{
	Field3 field(sc.x.size());
	fmmEvaluateField(workspace, parameters, sc.x, sc.y, sc.z, sc.s, field.x, field.y, field.z);
	return field;
}

Field3 directField(float softening, const Bodies& sc)
{
	Field3 field(sc.x.size());
	fmmEvaluateFieldDirect(softening, sc.x, sc.y, sc.z, sc.s, field.x, field.y, field.z);
	return field;
}

double adaptiveError(std::uint32_t order, std::uint32_t n, bool clustered)
{
	Bodies sc = bodies(n, 1u, 20.0f);
	if (clustered) {
		for (std::uint32_t i = 0; i < n / 2; ++i) {
			sc.x[i] *= 0.02f;
			sc.y[i] *= 0.02f;
			sc.z[i] *= 0.02f;
		}
	}
	FmmParameters parameters;
	parameters.expansionOrder = order;
	parameters.directThreshold = 256;
	FmmWorkspace workspace;
	return relativeL2(adaptiveField(workspace, parameters, sc), directField(parameters.softening, sc));
}

/*! FNV-1a over the bit patterns of the floats, independent of byte order. */
std::uint64_t hashFloats(std::uint64_t hash, const std::vector<float>& values)
{
	for (const float value : values) {
		std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
		for (int byte = 0; byte < 4; ++byte) {
			hash ^= bits & 0xffu;
			hash *= 0x100000001b3ull;
			bits >>= 8;
		}
	}
	return hash;
}

}  // namespace

// ---- Direct references -------------------------------------------------------------------------------

TEST(Fmm, TwoBodyFieldMatchesTheClosedForm)
{
	const std::vector<float> x{0.0f, 1.0f};
	const std::vector<float> zero{0.0f, 0.0f};
	const std::vector<float> s{1.0f, 1.0f};
	Field3 e(2);
	const float eps = 1e-3f;
	fmmEvaluateFieldDirect(eps, x, zero, zero, s, e.x, e.y, e.z);

	const float r2 = 1.0f + eps * eps;
	const float expected = 1.0f / (r2 * std::sqrt(r2));
	EXPECT_NEAR(e.x[0], expected, 1e-5f) << "body 0 is pulled toward +x";
	EXPECT_NEAR(e.x[1], -expected, 1e-5f) << "body 1 is pulled toward −x";
	EXPECT_NEAR(e.y[0], 0.0f, 1e-6f);
	EXPECT_NEAR(e.z[0], 0.0f, 1e-6f);
}

TEST(Fmm, EqualStrengthFieldSumsToZero)
{
	const std::uint32_t n = 64;
	Bodies sc{std::vector<float>(n), std::vector<float>(n), std::vector<float>(n), std::vector<float>(n, 1.0f)};
	std::uint32_t state = 12345u;
	for (std::uint32_t i = 0; i < n; ++i) {
		state = state * 1664525u + 1013904223u;
		sc.x[i] = static_cast<float>((state >> 8) & 0xffff) / 6553.6f - 5.0f;
		state = state * 1664525u + 1013904223u;
		sc.y[i] = static_cast<float>((state >> 8) & 0xffff) / 6553.6f - 5.0f;
		state = state * 1664525u + 1013904223u;
		sc.z[i] = static_cast<float>((state >> 8) & 0xffff) / 6553.6f - 5.0f;
	}
	const Field3 e = directField(1e-2f, sc);
	float sx = 0.0f;
	float sy = 0.0f;
	float sz = 0.0f;
	for (std::uint32_t i = 0; i < n; ++i) {
		sx += e.x[i];
		sy += e.y[i];
		sz += e.z[i];
	}
	EXPECT_NEAR(sx, 0.0f, 1e-3f);
	EXPECT_NEAR(sy, 0.0f, 1e-3f);
	EXPECT_NEAR(sz, 0.0f, 1e-3f);
}

TEST(Fmm, BelowTheThresholdTheFieldEqualsTheDirectReference)
{
	const std::uint32_t n = 200;
	const Cloud cloud = interleavedCloud(n, 999u);
	Bodies sc{cloud.x, cloud.y, cloud.z, std::vector<float>(n)};
	for (std::uint32_t i = 0; i < n; ++i) {
		sc.s[i] = i % 3 == 0 ? 2.0f : 1.0f;
	}
	const FmmParameters parameters;
	FmmWorkspace workspace;
	EXPECT_TRUE(adaptiveField(workspace, parameters, sc) == directField(parameters.softening, sc));
}

TEST(Fmm, MovingSourceDrivesAPerpendicularMagneticField)
{
	// Source at the origin moving along +x, target at +y: v × r = x̂ × ŷ = ẑ.
	const std::vector<float> x{0.0f, 0.0f};
	const std::vector<float> y{0.0f, 1.0f};
	const std::vector<float> z{0.0f, 0.0f};
	const std::vector<float> s{1.0f, 0.0f};
	const std::vector<float> vx{1.0f, 0.0f};
	const std::vector<float> vy{0.0f, 0.0f};
	const std::vector<float> vz{0.0f, 0.0f};
	Field3 b(2);
	fmmEvaluateBiotSavartDirect(1e-3f, x, y, z, s, vx, vy, vz, b.x, b.y, b.z);
	EXPECT_GT(b.z[1], 0.1f);
	EXPECT_NEAR(b.x[1], 0.0f, 1e-6f);
	EXPECT_NEAR(b.y[1], 0.0f, 1e-6f);
}

TEST(Fmm, AdaptiveBiotSavartMatchesTheDirectSumAndRepeatsExactly)
{
	const std::uint32_t n = 3000;
	const Bodies sc = bodies(n, 1u, 20.0f);
	const std::vector<float> vx = lcgCloud(n, 4, 2.0f);
	const std::vector<float> vy = lcgCloud(n, 5, 2.0f);
	const std::vector<float> vz = lcgCloud(n, 6, 2.0f);
	FmmParameters parameters;
	parameters.directThreshold = 256;
	FmmWorkspace workspace;

	Field3 b(n);
	Field3 direct(n);
	Field3 repeat(n);
	fmmEvaluateBiotSavart(workspace, parameters, sc.x, sc.y, sc.z, sc.s, vx, vy, vz, b.x, b.y, b.z);
	fmmEvaluateBiotSavartDirect(parameters.softening, sc.x, sc.y, sc.z, sc.s, vx, vy, vz, direct.x, direct.y,
	                            direct.z);
	EXPECT_LT(relativeL2(b, direct), 5e-3);

	fmmEvaluateBiotSavart(workspace, parameters, sc.x, sc.y, sc.z, sc.s, vx, vy, vz, repeat.x, repeat.y, repeat.z);
	EXPECT_TRUE(b == repeat);
}

TEST(Fmm, BelowTheThresholdBiotSavartEqualsTheDirectReference)
{
	const std::uint32_t n = 128;
	std::vector<std::vector<float>> columns(6, std::vector<float>(n));
	std::uint32_t state = 4242u;
	for (std::uint32_t i = 0; i < n; ++i) {
		for (std::vector<float>& column : columns) {
			state = state * 1664525u + 1013904223u;
			column[i] = static_cast<float>(state >> 9) / 4194304.0f - 1.0f;
		}
	}
	const std::vector<float> s(n, 1.0f);
	const FmmParameters parameters;
	FmmWorkspace workspace;
	Field3 b(n);
	Field3 direct(n);
	fmmEvaluateBiotSavart(workspace, parameters, columns[0], columns[1], columns[2], s, columns[3], columns[4],
	                      columns[5], b.x, b.y, b.z);
	fmmEvaluateBiotSavartDirect(parameters.softening, columns[0], columns[1], columns[2], s, columns[3], columns[4],
	                            columns[5], direct.x, direct.y, direct.z);
	EXPECT_TRUE(b == direct);
}

// ---- Parameters and workspace --------------------------------------------------------------------

TEST(Fmm, DefaultParametersAreFxGripsValues)
{
	const FmmParameters parameters;
	EXPECT_EQ(parameters.expansionOrder, 4u);
	EXPECT_FLOAT_EQ(parameters.theta, 0.5f);
	EXPECT_EQ(parameters.leafCapacity, 64u);
	EXPECT_EQ(parameters.directThreshold, 2048u);
	EXPECT_FLOAT_EQ(parameters.softening, 1e-3f);
	EXPECT_FALSE(parameters.parallelFor);
}

TEST(Fmm, AccuracyTiersSetTheOrderAndAcceptanceRatio)
{
	EXPECT_EQ(fmmParameters(FmmAccuracy::Draft).expansionOrder, 2u);
	EXPECT_FLOAT_EQ(fmmParameters(FmmAccuracy::Draft).theta, 0.7f);
	EXPECT_EQ(fmmParameters(FmmAccuracy::Standard).expansionOrder, 4u);
	EXPECT_FLOAT_EQ(fmmParameters(FmmAccuracy::Standard).theta, 0.5f);
	EXPECT_EQ(fmmParameters(FmmAccuracy::Fine).expansionOrder, 6u);
	EXPECT_FLOAT_EQ(fmmParameters(FmmAccuracy::Fine).theta, 0.4f);
	EXPECT_EQ(fmmParameters(FmmAccuracy::Fine).leafCapacity, 64u);
}

TEST(Fmm, NewWorkspaceHasNoArenaAndAMovedFromWorkspaceReportsZero)
{
	FmmWorkspace workspace;
	EXPECT_EQ(workspace.arenaHighWaterMark(), 0u);
	EXPECT_EQ(workspace.allocationCount(), 0u);
	FmmWorkspace moved(std::move(workspace));
	EXPECT_EQ(workspace.arenaHighWaterMark(), 0u);  // NOLINT(bugprone-use-after-move)
	EXPECT_EQ(moved.arenaHighWaterMark(), 0u);
}

TEST(Fmm, EmptyAndShortSpansAreNoOps)
{
	std::vector<float> out{7.0f};
	fmmEvaluateFieldDirect(1e-3f, {}, {}, {}, {}, out, out, out);
	EXPECT_EQ(out[0], 7.0f);

	const std::vector<float> two{0.0f, 1.0f};
	FmmWorkspace workspace;
	fmmEvaluateField(workspace, FmmParameters{}, two, two, two, two, out, out, out);
	EXPECT_EQ(out[0], 7.0f) << "an output span shorter than the input leaves it untouched";
	EXPECT_FALSE(FmmField::build(workspace, FmmParameters{}, {}, {}, {}, {}).has_value());
}

// ---- Adaptive field ------------------------------------------------------------------------------

TEST(Fmm, AdaptiveFieldMatchesTheDirectSumMoreCloselyAsTheOrderRises)
{
	const double e2 = adaptiveError(2, 3000, false);
	const double e4 = adaptiveError(4, 3000, false);
	EXPECT_LT(e2, 3e-2);
	EXPECT_LT(e4, 3e-3);
	EXPECT_LT(e4, e2);
}

TEST(Fmm, AdaptiveFieldStaysAccurateOnAClusteredDistribution)
{
	EXPECT_LT(adaptiveError(4, 4000, true), 5e-3);
}

TEST(Fmm, PerPointQueryMatchesTheDirectSumAtSourcesAndAtAFreshPoint)
{
	const std::uint32_t n = 3000;
	const Bodies sc = bodies(n, 41u, 20.0f);
	const FmmParameters parameters;
	FmmWorkspace workspace;
	const std::optional<FmmField> field = FmmField::build(workspace, parameters, sc.x, sc.y, sc.z, sc.s);
	ASSERT_TRUE(field.has_value());
	EXPECT_EQ(field->channelCount(), 1u);

	const Field3 direct = directField(parameters.softening, sc);
	Field3 queried(n);
	for (std::uint32_t i = 0; i < n; ++i) {
		const Float3 e = field->evaluateAt({sc.x[i], sc.y[i], sc.z[i]});
		queried.x[i] = e.x;
		queried.y[i] = e.y;
		queried.z[i] = e.z;
	}
	EXPECT_LT(relativeL2(queried, direct), 1e-2);

	const Float3 t{3.3f, -2.1f, 4.7f};
	const Float3 e = field->evaluateAt(t);
	double rx = 0;
	double ry = 0;
	double rz = 0;
	const double eps2 = static_cast<double>(parameters.softening) * parameters.softening;
	for (std::uint32_t j = 0; j < n; ++j) {
		const double dx = static_cast<double>(sc.x[j]) - t.x;
		const double dy = static_cast<double>(sc.y[j]) - t.y;
		const double dz = static_cast<double>(sc.z[j]) - t.z;
		const double r2 = dx * dx + dy * dy + dz * dz + eps2;
		const double w = sc.s[j] / (r2 * std::sqrt(r2));
		rx += w * dx;
		ry += w * dy;
		rz += w * dz;
	}
	const double diff = std::sqrt((e.x - rx) * (e.x - rx) + (e.y - ry) * (e.y - ry) + (e.z - rz) * (e.z - rz));
	// Inside a cloud the net field is a small residue of large opposed terms, so one point's
	// relative error runs wider than the aggregate above.
	EXPECT_LT(diff / (std::sqrt(rx * rx + ry * ry + rz * rz) + 1e-20), 2e-2);

	const Float3 outside = field->evaluateAt({100.0f, 0.0f, 0.0f});
	EXPECT_LT(outside.x, 0.0f) << "a point outside the tree walks from the root and is pulled back";
}

TEST(Fmm, BelowTheThresholdTheAdaptiveEntryPointEqualsTheDirectSumBitForBit)
{
	const Bodies sc = bodies(200, 5u, 8.0f);
	const FmmParameters parameters;
	FmmWorkspace workspace;
	EXPECT_TRUE(adaptiveField(workspace, parameters, sc) == directField(parameters.softening, sc));
}

TEST(Fmm, AdaptiveFieldRepeatsByteForByte)
{
	const Bodies sc = bodies(3000, 11u, 15.0f);
	FmmParameters parameters;
	parameters.directThreshold = 256;
	FmmWorkspace workspace;
	EXPECT_TRUE(adaptiveField(workspace, parameters, sc) == adaptiveField(workspace, parameters, sc));
}

TEST(Fmm, WarmEvaluationAtTheSameSizeAllocatesNothing)
{
	const Bodies sc = bodies(4000, 31u, 16.0f);
	FmmParameters parameters;
	parameters.directThreshold = 256;
	FmmWorkspace workspace;
	Field3 e(sc.x.size());
	fmmEvaluateField(workspace, parameters, sc.x, sc.y, sc.z, sc.s, e.x, e.y, e.z);
	const std::uint64_t afterWarm = workspace.allocationCount();
	EXPECT_GT(afterWarm, 0u);
	EXPECT_GT(workspace.arenaHighWaterMark(), 0u);
	for (int i = 0; i < 5; ++i) {
		fmmEvaluateField(workspace, parameters, sc.x, sc.y, sc.z, sc.s, e.x, e.y, e.z);
	}
	EXPECT_EQ(workspace.allocationCount(), afterWarm);
}

// ---- Determinism across threads and platforms ----------------------------------------------------

TEST(Fmm, SerialAndThreadedEvaluationsAreBitIdenticalForAnyThreadCount)
{
	const std::uint32_t n = 5000;
	Bodies sc = bodies(n, 21u, 18.0f);
	for (std::uint32_t i = 0; i < n; ++i) {
		sc.s[i] = i % 4 == 0 ? 2.0f : 1.0f;
	}
	FmmParameters serial;
	serial.directThreshold = 256;
	FmmWorkspace workspace;
	const Field3 reference = adaptiveField(workspace, serial, sc);
	for (const unsigned threads : {1u, 3u, 8u, 0u}) {
		FmmParameters threaded = serial;
		threaded.parallelFor = fmmThreadPoolParallelFor(threads);
		EXPECT_TRUE(adaptiveField(workspace, threaded, sc) == reference) << "threads " << threads;
	}
}

TEST(Fmm, ThreadedFieldBuildAnswersQueriesBitIdenticallyToASerialBuild)
{
	const std::uint32_t n = 4000;
	const Bodies sc = bodies(n, 51u, 12.0f);
	const FmmParameters serial;
	FmmParameters threaded;
	threaded.parallelFor = fmmThreadPoolParallelFor(4);
	FmmWorkspace workspace;
	const std::optional<FmmField> a = FmmField::build(workspace, serial, sc.x, sc.y, sc.z, sc.s);
	const std::optional<FmmField> b = FmmField::build(workspace, threaded, sc.x, sc.y, sc.z, sc.s);
	ASSERT_TRUE(a.has_value());
	ASSERT_TRUE(b.has_value());
	for (std::uint32_t i = 0; i < n; i += 7) {
		const Float3 t{sc.x[i], sc.y[i], sc.z[i]};
		EXPECT_EQ(a->evaluateAt(t), b->evaluateAt(t)) << "body " << i;
	}
}

TEST(Fmm, MultiChannelFieldEqualsSeparateSingleChannelFieldsBitForBit)
{
	const std::uint32_t n = 3000;
	const Bodies sc = bodies(n, 61u, 10.0f);
	const std::vector<float> c0 = lcgCloud(n, 71u, 2.0f);
	const std::vector<float> c1 = lcgCloud(n, 72u, 2.0f);
	const std::vector<float> c2 = lcgCloud(n, 73u, 2.0f);
	const std::span<const float> strengths[3] = {c0, c1, c2};
	const FmmParameters parameters;
	FmmWorkspace workspace;
	const std::optional<FmmField> shared = FmmField::buildChannels(workspace, parameters, sc.x, sc.y, sc.z, strengths);
	ASSERT_TRUE(shared.has_value());
	EXPECT_EQ(shared->channelCount(), 3u);
	EXPECT_EQ(shared->evaluateAt({0, 0, 0}), Float3{}) << "a multi-channel field answers only per channel";

	for (std::uint32_t c = 0; c < 3u; ++c) {
		const std::optional<FmmField> single = FmmField::build(workspace, parameters, sc.x, sc.y, sc.z, strengths[c]);
		ASSERT_TRUE(single.has_value());
		for (std::uint32_t i = 0; i < n; i += 13) {
			const Float3 t{sc.x[i], sc.y[i], sc.z[i]};
			Float3 all[3];
			shared->evaluateChannelsAt(t, all);
			EXPECT_EQ(all[c], single->evaluateAt(t)) << "channel " << c << " body " << i;
		}
	}
}

TEST(Fmm, BuiltFieldOutlivesAnOrderChangeInItsWorkspace)
{
	const std::uint32_t n = 3000;
	const Bodies sc = bodies(n, 81u, 10.0f);
	FmmWorkspace workspace;
	const std::optional<FmmField> field =
	    FmmField::build(workspace, fmmParameters(FmmAccuracy::Fine), sc.x, sc.y, sc.z, sc.s);
	ASSERT_TRUE(field.has_value());
	const Float3 before = field->evaluateAt({sc.x[0], sc.y[0], sc.z[0]});

	FmmParameters draft = fmmParameters(FmmAccuracy::Draft);
	draft.directThreshold = 256;
	(void)adaptiveField(workspace, draft, sc);
	EXPECT_EQ(field->evaluateAt({sc.x[0], sc.y[0], sc.z[0]}), before);
}

TEST(Fmm, FixedSceneProducesThePinnedBitsOnEveryPlatform)
{
	// The hash covers each accuracy tier of the batch field, the Biot-Savart field, and field queries.
	// Every platform and thread count must reproduce it; a change here is a change in results.
	const std::uint32_t n = 2500;
	const Bodies sc = bodies(n, 2026u, 16.0f);
	const std::vector<float> vx = lcgCloud(n, 3001u, 2.0f);
	const std::vector<float> vy = lcgCloud(n, 3002u, 2.0f);
	const std::vector<float> vz = lcgCloud(n, 3003u, 2.0f);
	FmmWorkspace workspace;
	std::uint64_t hash = 0xcbf29ce484222325ull;
	for (const FmmAccuracy accuracy : {FmmAccuracy::Draft, FmmAccuracy::Standard, FmmAccuracy::Fine}) {
		FmmParameters parameters = fmmParameters(accuracy);
		parameters.directThreshold = 256;
		parameters.parallelFor = fmmThreadPoolParallelFor(3);
		const Field3 e = adaptiveField(workspace, parameters, sc);
		hash = hashFloats(hashFloats(hashFloats(hash, e.x), e.y), e.z);
	}
	FmmParameters parameters;
	parameters.directThreshold = 256;
	Field3 b(n);
	fmmEvaluateBiotSavart(workspace, parameters, sc.x, sc.y, sc.z, sc.s, vx, vy, vz, b.x, b.y, b.z);
	hash = hashFloats(hashFloats(hashFloats(hash, b.x), b.y), b.z);

	const std::optional<FmmField> field = FmmField::build(workspace, parameters, sc.x, sc.y, sc.z, sc.s);
	ASSERT_TRUE(field.has_value());
	std::vector<float> queries;
	for (std::uint32_t i = 0; i < n; i += 25) {
		const Float3 e = field->evaluateAt({sc.x[i], sc.y[i], sc.z[i]});
		queries.insert(queries.end(), {e.x, e.y, e.z});
	}
	hash = hashFloats(hash, queries);

	// Computed on macOS arm64 (AppleClang, Debug).
	EXPECT_EQ(hash, 0xb10131a783b2bc29ull) << std::hex << "hash 0x" << hash;
}

// ---- Performance smoke ---------------------------------------------------------------------------

TEST(FmmPerf, LargeThreadedEvaluationMatchesSampledDirectSums)
{
	const std::uint32_t n = 20000;
	const Bodies sc = bodies(n, 1u, 27.0f);
	FmmParameters parameters;
	parameters.directThreshold = 256;
	parameters.parallelFor = fmmThreadPoolParallelFor();
	FmmWorkspace workspace;
	const auto start = std::chrono::steady_clock::now();
	const Field3 e = adaptiveField(workspace, parameters, sc);
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	RecordProperty("fmm20kSeconds", std::to_string(seconds));

	Field3 sampled(0);
	Field3 reference(0);
	const double eps2 = static_cast<double>(parameters.softening) * parameters.softening;
	for (std::uint32_t i = 0; i < n; i += 97) {
		double rx = 0;
		double ry = 0;
		double rz = 0;
		for (std::uint32_t j = 0; j < n; ++j) {
			if (j == i) {
				continue;
			}
			const double dx = static_cast<double>(sc.x[j]) - sc.x[i];
			const double dy = static_cast<double>(sc.y[j]) - sc.y[i];
			const double dz = static_cast<double>(sc.z[j]) - sc.z[i];
			const double r2 = dx * dx + dy * dy + dz * dz + eps2;
			const double w = 1.0 / (r2 * std::sqrt(r2));
			rx += w * dx;
			ry += w * dy;
			rz += w * dz;
		}
		sampled.x.push_back(e.x[i]);
		sampled.y.push_back(e.y[i]);
		sampled.z.push_back(e.z[i]);
		reference.x.push_back(static_cast<float>(rx));
		reference.y.push_back(static_cast<float>(ry));
		reference.z.push_back(static_cast<float>(rz));
	}
	EXPECT_LT(relativeL2(sampled, reference), 3e-3);
}
