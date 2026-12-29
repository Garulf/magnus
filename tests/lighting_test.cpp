#include "core/lighting.h"

#include <doctest/doctest.h>
#include <limits>

using namespace magnus;

TEST_CASE("a light becomes a small sphere with a floor on its size")
{
	const auto large = MatchSphere({ { 1, 1, 1 }, 1.0f, 400.0f }, 1.0f);
	REQUIRE(large);
	CHECK(large->radius == doctest::Approx(10.0f));
	CHECK(MatchSphere({ { 1, 1, 1 }, 1.0f, 4.0f }, 1.0f)->radius == doctest::Approx(0.5f));
}

TEST_CASE("irradiance halfway to the radius does not depend on the sphere's size")
{
	const auto irradiance = [](float lightRadius) {
		const auto  sphere = MatchSphere({ { 1, 1, 1 }, 1.0f, lightRadius }, 1.0f).value();
		const float ratio = sphere.radius / (0.5f * lightRadius);
		return sphere.radiance.x * ratio * ratio;
	};
	CHECK(irradiance(400.0f) == doctest::Approx(irradiance(4.0f)));
}

TEST_CASE("light colours are converted to linear light")
{
	const auto sphere = MatchSphere({ { 1.0f, 0.5f, 0.0f }, 1.0f, 100.0f }, 1.0f).value();
	CHECK(sphere.radiance.y / sphere.radiance.x == doctest::Approx(0.2176f).epsilon(1e-3));
	CHECK(sphere.radiance.z == 0.0f);
}

TEST_CASE("lights that cannot shine are left out")
{
	CHECK_FALSE(MatchSphere({ { 1, 1, 1 }, -1.0f, 100.0f }, 1.0f));
	CHECK_FALSE(MatchSphere({ { 1, 1, 1 }, 1.0f, 0.0f }, 1.0f));
	CHECK_FALSE(MatchSphere({ { 0, 0, 0 }, 1.0f, 100.0f }, 1.0f));
	CHECK_FALSE(MatchSphere({ { 1, 1, 1 }, std::numeric_limits<float>::quiet_NaN(), 100.0f }, 1.0f));
}

TEST_CASE("the sun's angles follow its direction")
{
	CHECK(SkyAnglesFrom({ 0, 0, 1 }, 0).elevationDegrees == doctest::Approx(90.0f));
	CHECK(SkyAnglesFrom({ 1, 0, -1 }, 0).elevationDegrees == doctest::Approx(-45.0f));
	CHECK(SkyAnglesFrom({ 0, 1, 0 }, 0).rotationDegrees == doctest::Approx(90.0f));
	CHECK(SkyAnglesFrom({ 0, -1, 0 }, 0).rotationDegrees == doctest::Approx(270.0f));
	CHECK(SkyAnglesFrom({ 1, 0, 0 }, 30).rotationDegrees == doctest::Approx(330.0f));
}

TEST_CASE("the sun is the game's by day and passes under the ground at night")
{
	const Vec3 gameSun{ 300, 0, 400 };
	CHECK(DirectionToSun(gameSun, { 10.0f, 7.0f, 19.0f }).z == doctest::Approx(0.8f));
	CHECK(DirectionToSun(gameSun, { 1.0f, 7.0f, 19.0f }).z == doctest::Approx(-1.0f));

	const Vec3 dusk = DirectionToSun(gameSun, { 19.0f, 7.0f, 19.0f });
	CHECK(dusk.x == doctest::Approx(-1.0f));
	const Vec3 dawn = DirectionToSun(gameSun, { 7.0f, 7.0f, 19.0f });
	CHECK(dawn.x == doctest::Approx(1.0f));
}

TEST_CASE("the moon takes the colour of the night light but not its brightness")
{
	const Vec3 dim = MoonTint({ 0.1f, 0.2f, 0.3f });
	const Vec3 bright = MoonTint({ 0.2f, 0.4f, 0.6f });
	CHECK(dim.x == doctest::Approx(bright.x));
	CHECK(dim.z == doctest::Approx(bright.z));
	CHECK(dim.z > dim.y);
	CHECK(0.2126f * dim.x + 0.7152f * dim.y + 0.0722f * dim.z == doctest::Approx(1.0f));
	CHECK(MoonTint({ 0, 0, 0 }) == Vec3{ 1, 1, 1 });
	CHECK(MoonTint({ 0, 0, 1 }).z == doctest::Approx(4.0f));
}

TEST_CASE("the vertical field of view comes from the frustum's slopes")
{
	CHECK(VerticalFovDegrees(1.0f, -1.0f) == doctest::Approx(90.0f));
}

TEST_CASE("the hands keep their own field of view and follow the world's zoom")
{
	CHECK(HandsFovDegrees(50.0f, 80.0f, 80.0f) == doctest::Approx(50.0f));
	CHECK(HandsFovDegrees(90.0f, 90.0f, 60.0f) == doctest::Approx(60.0f));
	CHECK(HandsFovDegrees(50.0f, 0.0f, 80.0f) == doctest::Approx(50.0f));
}
