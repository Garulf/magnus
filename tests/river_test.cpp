#include "core/river.h"

#include "core/water.h"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace magnus;

namespace
{
	// A current that turns by some degrees on its way east, with a little grain so that it does not count as filler.
	std::vector<std::uint8_t> PaintCurrent(float startDegrees, float turnDegrees)
	{
		std::vector<std::uint8_t> picture(RiverCurrents::kPictureBytes);
		for (int row = 0; row < RiverCurrents::kPictureSize; ++row) {
			for (int column = 0; column < RiverCurrents::kPictureSize; ++column) {
				const float grain = (row + column) % 2 == 0 ? 0.5f : -0.5f;
				const float angle = (startDegrees + turnDegrees * static_cast<float>(column) / RiverCurrents::kPictureSize + grain) / 57.29578f;
				auto*       texel = picture.data() + (row * RiverCurrents::kPictureSize + column) * 4;
				texel[0] = 255;
				texel[1] = static_cast<std::uint8_t>(std::lround((std::sin(angle) + 1.0f) * 127.5f));
				texel[2] = static_cast<std::uint8_t>(std::lround((std::cos(angle) + 1.0f) * 127.5f));
				texel[3] = 255;
			}
		}
		return picture;
	}

	std::span<const std::uint8_t, RiverCurrents::kPictureBytes> Whole(const std::vector<std::uint8_t>& picture)
	{
		return std::span<const std::uint8_t, RiverCurrents::kPictureBytes>(picture.data(), RiverCurrents::kPictureBytes);
	}

	SceneVertex Laid(const RiverCurrents& currents, WorldCell cell, float x, float y)
	{
		SceneVertex vertex{};
		vertex.position[0] = x;
		vertex.position[1] = y;
		currents.LayWaves(cell, { &vertex, 1 }, {});
		return vertex;
	}
}

TEST_CASE("cells are counted from the south-west, also below zero")
{
	CHECK(CellAt({ 14336.0f, -47104.0f, 0.0f }) == WorldCell{ 3, -12 });
	CHECK(CellAt({ -1.0f, 4096.0f, 0.0f }) == WorldCell{ -1, 1 });
}

TEST_CASE("waves on a straight river are laid along its current at their own size")
{
	RiverCurrents currents;
	currents.Learn({ 0, 0 }, Whole(PaintCurrent(90.0f, 0.0f)));
	const auto south = Laid(currents, { 0, 0 }, 2048.0f, 1024.0f);
	const auto north = Laid(currents, { 0, 0 }, 2048.0f, 3072.0f);
	const auto east = Laid(currents, { 0, 0 }, 3072.0f, 1024.0f);
	CHECK(north.texcoord[0] - south.texcoord[0] == doctest::Approx(2048.0f / kWaveTile).epsilon(0.02));
	CHECK(std::fabs(north.texcoord[1] - south.texcoord[1]) < 0.05f);
	CHECK(east.texcoord[1] - south.texcoord[1] == doctest::Approx(-1024.0f / kWaveTile).epsilon(0.02));
	CHECK(std::fabs(east.texcoord[0] - south.texcoord[0]) < 0.05f);
}

TEST_CASE("waves follow a bend and meet those of the next cell")
{
	RiverCurrents currents;
	currents.Learn({ 0, 0 }, Whole(PaintCurrent(0.0f, 30.0f)));
	currents.Learn({ 1, 0 }, Whole(PaintCurrent(30.0f, 30.0f)));
	for (const float y : { 100.0f, 2000.0f, 4000.0f }) {
		const auto left = Laid(currents, { 0, 0 }, 4096.0f, y);
		const auto right = Laid(currents, { 1, 0 }, 4096.0f, y);
		CHECK(left.texcoord[0] == doctest::Approx(right.texcoord[0]));
		CHECK(left.texcoord[1] == doctest::Approx(right.texcoord[1]));
	}
	const auto from = Laid(currents, { 1, 0 }, 7000.0f, 2000.0f);
	const auto to = Laid(currents, { 1, 0 }, 7100.0f, 2100.0f);
	CHECK(to.texcoord[0] > from.texcoord[0] + 100.0f / kWaveTile);
}

TEST_CASE("a cell without a current keeps its waves as they were")
{
	RiverCurrents currents;
	CHECK_FALSE(currents.Knows({ 0, 0 }));
	SceneVertex vertex{};
	vertex.texcoord[0] = 7.0f;
	currents.LayWaves({ 0, 0 }, { &vertex, 1 }, {});
	CHECK(vertex.texcoord[0] == 7.0f);
	currents.Learn({ 0, 0 }, Whole(PaintCurrent(0.0f, 0.0f)));
	CHECK(currents.Knows({ 0, 0 }));
	currents.Forget();
	CHECK_FALSE(currents.Knows({ 0, 0 }));
}
