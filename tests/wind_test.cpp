#include "core/wind.h"

#include <doctest/doctest.h>
#include <limits>
#include <vector>

using namespace magnus;

namespace
{
	SceneVertex At(float height, std::uint32_t alpha)
	{
		SceneVertex vertex{};
		vertex.position[2] = height;
		vertex.color = alpha << 24 | 0xFFFFFFu;
		return vertex;
	}
}

TEST_CASE("a blade stands still at its foot and moves most at its tip")
{
	const std::vector blade{ At(0, 0), At(0, 0), At(40, 255), At(40, 255) };
	const auto        bend = FitBend(blade);
	CHECK(bend.Bends());
	CHECK(bend.atGround == doctest::Approx(0.0f));
	CHECK(bend.atGround + 40.0f * bend.perHeight == doctest::Approx(0.5f));
}

TEST_CASE("grass without weights or height does not bend by height")
{
	CHECK_FALSE(FitBend({}).Bends());
	CHECK_FALSE(FitBend(std::vector{ At(0, 0), At(40, 0) }).Bends());
	CHECK(FitBend(std::vector{ At(5, 255), At(5, 255) }).perHeight == 0.0f);
}

TEST_CASE("stronger weather bends grass more, up to the game's limit")
{
	CHECK(GrassWindStrength(0.0f, {}) == doctest::Approx(5.0f));
	CHECK(GrassWindStrength(0.25f, {}) == doctest::Approx(35.0f));
	CHECK(GrassWindStrength(1.0f, {}) == doctest::Approx(60.0f));
	CHECK(GrassWindStrength(1.0f, { .multiplier = 0.5f }) == doctest::Approx(30.0f));
	CHECK(GrassWindStrength(std::numeric_limits<float>::quiet_NaN(), {}) == 0.0f);
}

TEST_CASE("the wind's time follows the game's timer and the grass's own pace")
{
	CHECK(GrassWindTime(600.0f, 1.0f) == doctest::Approx(6.2831853f));
	CHECK(GrassWindTime(600.0f, 2.0f) == doctest::Approx(12.566371f));
}

TEST_CASE("far grass stands still")
{
	CHECK(FadeToStill(0.0f, 1000.0f) == 1.0f);
	CHECK(FadeToStill(750.0f, 1000.0f) == doctest::Approx(1.0f));
	CHECK(FadeToStill(875.0f, 1000.0f) == doctest::Approx(0.5f));
	CHECK(FadeToStill(2000.0f, 1000.0f) == 0.0f);
	CHECK(FadeToStill(10.0f, 0.0f) == 0.0f);
}

TEST_CASE("leaves flutter by the tree's own amplitude and pace")
{
	const auto flutter = FlutterOf({ .amplitude = 2.0f, .frequency = 0.5f, .seconds = 1.0f, .magnitude = 1.0f });
	CHECK(flutter.width == doctest::Approx(2.2f));
	CHECK(flutter.phase == doctest::Approx(0.3f * 6.2831853f));
	CHECK(FlutterOf({ .amplitude = 2.0f, .frequency = 1.0f, .seconds = 1000.0f, .magnitude = 1.0f }).phase < 6.2832f);
	CHECK(FlutterOf({ .amplitude = -1.0f }).width == 0.0f);
	CHECK(FlutterOf({ .amplitude = std::numeric_limits<float>::quiet_NaN() }).width == 0.0f);
}
