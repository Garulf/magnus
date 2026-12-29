#include "core/grass.h"

#include <doctest/doctest.h>

#include <array>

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
	const auto tufts = DecodeTufts(kTuft, false);
	REQUIRE(tufts.size() == 1);
	CHECK(tufts[0].Apply({ 0, 0, 0 }) == Vec3{ 100, 2, 1 });
	CHECK(tufts[0].Apply({ 1, 0, 0 }) == Vec3{ 100, 3, 1 });
	CHECK(tufts[0].Apply({ 0, 1, 2 }) == Vec3{ 99, 2, 4 });
}

TEST_CASE("evenly scaled grass grows in width too")
{
	CHECK(DecodeTufts(kTuft, true)[0].Apply({ 2, 0, 0 }) == Vec3{ 100, 5, 1 });
}

TEST_CASE("broken and half-written tufts are left out")
{
	auto broken = kTuft;
	broken[1] = kInfinite;
	CHECK(DecodeTufts(broken, false).empty());
	CHECK(DecodeTufts(std::span(kTuft).first(10), false).empty());
}

TEST_CASE("tufts are checked against the box the game gives for them")
{
	const auto    tufts = DecodeTufts(kTuft, false);
	GameTransform cell;
	cell.translation = { 50'000, 0, 0 };
	CHECK(TuftsFillBox(tufts, cell, { 50'100, 0, 0 }, { 10, 10, 10 }));
	CHECK_FALSE(TuftsFillBox(tufts, {}, { 50'100, 0, 0 }, { 10, 10, 10 }));
	CHECK_FALSE(TuftsFillBox({}, cell, { 50'100, 0, 0 }, { 10, 10, 10 }));
}
