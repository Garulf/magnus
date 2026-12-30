#include "core/water.h"

#include <doctest/doctest.h>

#include <limits>

using namespace magnus;

namespace
{
	constexpr WaterKind kRiver{
		.shallowColor = { 0.15f, 0.153f, 0.094f },
		.deepColor = { 0.02f, 0.055f, 0.07f },
		.fogDepth = 150.0f,
		.fresnel = 0.1f,
		.sparkleStrength = 2.89f,
		.sparklePower = 3521.0f,
	};
}

TEST_CASE("water fades light by its own tint over the game's fog depth")
{
	const auto look = LookOf({ .shallowColor = { 0.2f, 0.4f, 0.4f }, .deepColor = { 0.1f, 0.2f, 0.4f }, .fogDepth = 300.0f });
	CHECK(look.distance == 300.0f);
	CHECK(look.transmittance.z == doctest::Approx(0.2f));
	CHECK(look.transmittance.y < look.transmittance.z);
	CHECK(look.transmittance.x < look.transmittance.y);
	CHECK(look.transmittance.x >= 0.01f);
}

TEST_CASE("a river mirrors and glitters as strongly as the game says")
{
	const auto look = LookOf(kRiver);
	CHECK(look.mirror == doctest::Approx(5.0f));
	CHECK(look.sparkle == doctest::Approx(1.16f).epsilon(0.01));
	CHECK(look.sparklePower == 3521.0f);
	CHECK(look.scatter.x > 0.0f);
	CHECK(look.scatter.y > look.scatter.x);
	CHECK(look.scatter.y < 0.65f);
}

TEST_CASE("pale water never throws back more light than it gets")
{
	const auto milky = LookOf({ .shallowColor = { 1.0f, 1.0f, 1.0f }, .deepColor = { 0.8f, 0.9f, 1.0f }, .fogDepth = 300.0f });
	CHECK(milky.scatter.z == doctest::Approx(0.65f));
	CHECK(milky.scatter.x < milky.scatter.z);
}

TEST_CASE("water without glints stays real water on top")
{
	const auto still = LookOf({ .shallowColor = { 0.2f, 0.4f, 0.4f }, .fogDepth = 300.0f, .sparkleStrength = 1.0f, .sparklePower = 1.0f });
	CHECK(still.sparkle == 0.0f);
	CHECK(still.sparklePower == 1.0f);
	CHECK(still.mirror == 1.0f);
}

TEST_CASE("ripples are as steep as the game's")
{
	CHECK(SteepnessOf({ 0.7f, 0.63f, 0.47f }, false) == doctest::Approx(0.744f).epsilon(0.01));
	CHECK(SteepnessOf({ 0.7f, 0.63f, 0.47f }, true) == doctest::Approx(0.354f).epsilon(0.01));
	CHECK(SteepnessOf({ 5.0f, 0.0f, 0.0f }, false) == 1.0f);
	CHECK(SteepnessOf({ std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f }, false) == 1.0f);
}

TEST_CASE("water without usable values gets the usual ones")
{
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const auto  usual = LookOf({});
	CHECK(usual.distance == 500.0f);
	CHECK(usual.transmittance.y == doctest::Approx(0.2f));
	CHECK(LookOf({ .fogDepth = nan, .fresnel = nan, .sparkleStrength = nan, .sparklePower = nan }) == usual);
	CHECK(LookOf({ .fogDepth = 1e9f }).distance == 16384.0f);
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
	CHECK(east.texcoord[0] == doctest::Approx(6144.0f / kWaveTile));
	CHECK(west.texcoord[0] == doctest::Approx(east.texcoord[0]));
	CHECK(west.texcoord[1] == doctest::Approx(512.0f / kWaveTile));
}
