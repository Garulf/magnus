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

TEST_CASE("the sky is as bright as the game's by day and free by night")
{
	CHECK(SkyLimit({ 1.0f, 0.5f, 0.2f }, 0.0f) == doctest::Approx(1.0f));
	CHECK(SkyLimit({ 0.5f, 0.5f, 0.5f }, 0.0f) < 0.3f);
	CHECK(SkyLimit({ 0.5f, 0.5f, 0.5f }, 0.5f) > SkyLimit({ 0.5f, 0.5f, 0.5f }, 0.0f));
	CHECK(SkyLimit({ 0.5f, 0.5f, 0.5f }, 1.0f) == 0.0f);
	CHECK(SkyLimit({}, 0.0f) > 0.0f);
}

TEST_CASE("fog shines more by night")
{
	CHECK(FogLevel(0.0f) >= 1.0f);
	CHECK(FogLevel(1.0f) > FogLevel(0.5f));
	CHECK(FogLevel(7.0f) == FogLevel(1.0f));
}
