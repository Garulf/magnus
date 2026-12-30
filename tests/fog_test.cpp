#include "core/fog.h"

#include <doctest/doctest.h>
#include <limits>

using namespace magnus;

TEST_CASE("the fog keeps the game's distances and growth")
{
	const auto fog = MatchFog({ .start = 7000.0f, .end = 77000.0f, .power = 0.5f, .max = 0.6f });
	REQUIRE(fog);
	CHECK(fog->start == doctest::Approx(100.0f));
	CHECK(fog->end == doctest::Approx(1100.0f));
	CHECK(fog->power == 0.5f);
	CHECK(fog->max == 0.6f);
}

TEST_CASE("fog that would start behind the eye starts at the eye")
{
	const auto fog = MatchFog({ .start = -500.0f, .end = 7000.0f, .power = 1.0f, .max = 3.0f });
	REQUIRE(fog);
	CHECK(fog->start == 0.0f);
	CHECK(fog->max == 1.0f);
}

TEST_CASE("weather without fog gives none")
{
	CHECK_FALSE(MatchFog({ .start = 100.0f, .end = 100.0f }));
	CHECK_FALSE(MatchFog({ .start = -100.0f, .end = -50.0f }));
	CHECK_FALSE(MatchFog({ .start = 0.0f, .end = 1000.0f, .power = 1.0f, .max = 0.0f }));
	CHECK_FALSE(MatchFog({ .start = 0.0f, .end = std::numeric_limits<float>::infinity() }));
}

TEST_CASE("the sky is as bright as the game's, which darkens it at night")
{
	CHECK(SkyLimit({ 1.0f, 0.5f, 0.2f }, 0.0f) == doctest::Approx(0.36f));
	CHECK(SkyLimit({ 0.7f, 0.7f, 0.7f }, 0.0f) < SkyLimit({ 1.0f, 0.5f, 0.2f }, 0.0f));
	CHECK(SkyLimit({ 1.0f, 0.5f, 0.2f }, 1.0f) == doctest::Approx(0.13f));
	CHECK(SkyLimit({ 1.0f, 0.5f, 0.2f }, 0.5f) < SkyLimit({ 1.0f, 0.5f, 0.2f }, 0.0f));
	CHECK(SkyLimit({ std::numeric_limits<float>::infinity(), 0.0f, 0.0f }, 0.0f) > 0.0f);
	CHECK(SkyLimit({}, 0.0f) > 0.0f);
}

TEST_CASE("sunbeams take the colour of the sun and the strength of the weather")
{
	const Vec3 morning = SunbeamsIn({ 0.8f, 0.6f, 0.5f }, 4.0f);
	CHECK(morning.x == doctest::Approx(0.64f));
	CHECK(morning.x / morning.z == doctest::Approx(1.6f));
	CHECK(SunbeamsIn({ 1.0f, 1.0f, 1.0f }, 0.0f).y == 0.0f);
	CHECK(SunbeamsIn({ 1.0f, 1.0f, 1.0f }, -3.0f).y == 0.0f);
	CHECK(SunbeamsIn({ 1.0f, 1.0f, 1.0f }, std::numeric_limits<float>::quiet_NaN()).y == 0.0f);
}

TEST_CASE("haze brighter than white keeps its hue in the level")
{
	const auto dim = SplitGlow({ { 0.2f, 0.4f, 0.5f } });
	CHECK(dim.level == 1.0f);
	CHECK(dim.colors[0].z == doctest::Approx(0.5f));

	const auto bright = SplitGlow({ { 1.0f, 2.0f, 0.5f }, { 0.5f, 0.5f, 0.5f } });
	CHECK(bright.colors[0].y == doctest::Approx(1.0f));
	CHECK(bright.colors[0].x == doctest::Approx(0.5f));
	CHECK(bright.colors[1].x == doctest::Approx(0.25f));
	CHECK(bright.level == doctest::Approx(4.5948f));
}
