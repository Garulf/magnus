#include "core/water.h"

#include <doctest/doctest.h>

#include <limits>

using namespace magnus;

TEST_CASE("water fades light by its own tint over the game's fog depth")
{
	const auto medium = MediumOf({ 0.2f, 0.4f, 0.4f }, { 0.1f, 0.2f, 0.4f }, 300.0f);
	CHECK(medium.distance == 300.0f);
	CHECK(medium.transmittance.z == doctest::Approx(0.2f));
	CHECK(medium.transmittance.y < medium.transmittance.z);
	CHECK(medium.transmittance.x < medium.transmittance.y);
	CHECK(medium.transmittance.x >= 0.01f);
}

TEST_CASE("water without usable values gets the usual ones")
{
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const auto  usual = MediumOf({ 0, 0, 0 }, { 0, 0, 0 }, 0.0f);
	CHECK(usual.distance == 500.0f);
	CHECK(usual.transmittance.y == doctest::Approx(0.2f));
	CHECK(MediumOf({ 0, 0, 0 }, { 0, 0, 0 }, nan) == usual);
	CHECK(MediumOf({ 0, 0, 0 }, { 0, 0, 0 }, 1e9f).distance == 16384.0f);
}

TEST_CASE("neighbouring water planes share their waves at the edge")
{
	SceneVertex east{}, west{};
	east.position[0] = 2048.0f;
	west.position[0] = -2048.0f;
	GameTransform first, second;
	first.translation = { 4096.0f, 512.0f, 0.0f };
	second.translation = { 8192.0f, 512.0f, 0.0f };
	MapWavesToWorld({ &east, 1 }, first);
	MapWavesToWorld({ &west, 1 }, second);
	CHECK(east.texcoord[0] == doctest::Approx(6.0f));
	CHECK(west.texcoord[0] == doctest::Approx(east.texcoord[0]));
	CHECK(west.texcoord[1] == doctest::Approx(0.5f));
}
