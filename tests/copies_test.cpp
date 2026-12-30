#include "core/copies.h"

#include <doctest/doctest.h>

#include <array>
#include <span>
#include <vector>

using namespace magnus;

namespace
{
	constexpr std::uint16_t kZero = 0x0000;
	constexpr std::uint16_t kHalf = 0x3800;
	constexpr std::uint16_t kOne = 0x3C00;
	constexpr std::uint16_t kMinusOne = 0xBC00;
	constexpr std::uint16_t kTwo = 0x4000;
	constexpr std::uint16_t kHundred = 0x5640;
	constexpr std::uint16_t kInfinite = 0x7C00;

	// Stands at (100, 2, 1), a quarter turn about Z, half again as tall.
	constexpr std::array<std::uint16_t, kHalvesPerTuft> kTuft{ kHundred, kTwo, kOne, kZero, kZero, kMinusOne, kZero, kZero,
		kOne, kZero, kZero, kOne, kZero, kHalf, kZero, kZero };
}

TEST_CASE("a tuft of grass stands, turns and grows as the game's shader has it")
{
	const auto tufts = DecodeTufts(kTuft, kHalvesPerTuft, false);
	REQUIRE(tufts.size() == 1);
	REQUIRE(tufts[0].copies.size() == 1);
	const auto& tuft = tufts[0].copies[0];
	CHECK(tuft.Apply({ 0, 0, 0 }) == Vec3{ 100, 2, 1 });
	CHECK(tuft.Apply({ 1, 0, 0 }) == Vec3{ 100, 3, 1 });
	CHECK(tuft.Apply({ 0, 1, 2 }) == Vec3{ 99, 2, 4 });
}

TEST_CASE("evenly scaled grass grows in width too")
{
	CHECK(DecodeTufts(kTuft, kHalvesPerTuft, true).at(0).copies.at(0).Apply({ 2, 0, 0 }) == Vec3{ 100, 5, 1 });
}

TEST_CASE("tufts are sorted by how dark the game draws them")
{
	std::vector<std::uint16_t> three;
	for (const auto brightness : { kTwo, kHalf, kOne }) {
		auto tuft = kTuft;
		tuft[3] = brightness;
		three.insert(three.end(), tuft.begin(), tuft.end());
	}
	const auto shades = DecodeTufts(three, kHalvesPerTuft, false);
	REQUIRE(shades.size() == 2);
	CHECK(shades[0].brightness == 0.5f);
	CHECK(shades[0].copies.size() == 1);
	CHECK(shades[1].brightness == 1.0f);
	CHECK(shades[1].copies.size() == 2);
}

TEST_CASE("broken and half-written tufts are left out")
{
	auto broken = kTuft;
	broken[1] = kInfinite;
	CHECK(DecodeTufts(broken, kHalvesPerTuft, false).empty());
	CHECK(DecodeTufts(std::span(kTuft).first(10), kHalvesPerTuft, false).empty());
}

TEST_CASE("a distant tree stands, turns and grows")
{
	// At (100, 2, 1), a quarter turn, twice as large, followed by two halves of something else.
	constexpr std::array<std::uint16_t, 16> trees{ kHundred, kTwo, kOne, kTwo, kZero, kOne, kOne, kInfinite,
		kOne, kZero, kZero, kOne, kOne, kZero, kOne, kInfinite };
	const auto placed = DecodeDistantTrees(trees, 8);
	REQUIRE(placed.size() == 2);
	CHECK(placed[0].Apply({ 1, 0, 3 }) == Vec3{ 100, 4, 7 });
	CHECK(placed[1].Apply({ 1, 0, 3 }) == Vec3{ 2, 0, 3 });
	CHECK(DecodeDistantTrees(trees, 4).empty());
}
