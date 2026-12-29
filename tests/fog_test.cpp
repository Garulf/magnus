#include "core/fog.h"

#include <cmath>
#include <doctest/doctest.h>
#include <limits>

using namespace magnus;

namespace
{
	float HiddenAt(const Haze& haze, float meters)
	{
		return 1.0f - std::exp(-3.912f * meters / haze.visibilityMeters);
	}
}

TEST_CASE("the haze hides as much as the game's fog where that is halfway up")
{
	const auto even = MatchFog({ .start = 0.0f, .end = 70000.0f, .power = 1.0f, .max = 1.0f });
	REQUIRE(even);
	CHECK(HiddenAt(*even, 500.0f) == doctest::Approx(0.5f));

	const auto thin = MatchFog({ .start = 7000.0f, .end = 77000.0f, .power = 0.5f, .max = 0.6f });
	REQUIRE(thin);
	CHECK(HiddenAt(*thin, 350.0f) == doctest::Approx(0.3f));
	CHECK(thin->clearMeters == doctest::Approx(100.0f));
}

TEST_CASE("weather without fog gives no haze")
{
	CHECK_FALSE(MatchFog({ .start = 100.0f, .end = 100.0f }));
	CHECK_FALSE(MatchFog({ .start = 0.0f, .end = 1000.0f, .power = 1.0f, .max = 0.0f }));
	CHECK_FALSE(MatchFog({ .start = 0.0f, .end = std::numeric_limits<float>::infinity() }));
}

TEST_CASE("the fog's tint leaves out the light it was painted for")
{
	const Vec3 tint = FogTint({ 0.4f, 0.4f, 0.2f }, { 1.0f, 0.5f, 0.5f });
	CHECK(tint.x == doctest::Approx(0.5f));
	CHECK(tint.y == doctest::Approx(1.0f));
	CHECK(tint.z == doctest::Approx(0.5f));
	CHECK(FogTint({}, { 1, 1, 1 }) == Vec3{ 1, 1, 1 });
}
