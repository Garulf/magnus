#include "core/color.h"
#include "core/lighting.h"

#include <doctest/doctest.h>
#include <array>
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

TEST_CASE("the sun shines from where the game's sunlight comes from by day and passes under the ground at night")
{
	const GameSun sun{ .disc = { 300, 0, 30 }, .light = { 3, 0, 4 } };
	CHECK(DirectionToSun(sun, { 10.0f, 7.0f, 19.0f }).z == doctest::Approx(0.8f));
	CHECK(DirectionToSun(sun, { 1.0f, 7.0f, 19.0f }).z == doctest::Approx(-1.0f));

	const Vec3 dusk = DirectionToSun(sun, { 19.0f, 7.0f, 19.0f });
	CHECK(dusk.x == doctest::Approx(-1.0f));
	const Vec3 dawn = DirectionToSun(sun, { 7.0f, 7.0f, 19.0f });
	CHECK(dawn.x == doctest::Approx(1.0f));
}

TEST_CASE("the sun leaves the horizon with its disc and reaches the sunlight's place within a quarter of an hour")
{
	const GameSun sun{ .disc = { 1, 0, 0 }, .light = { 0, 0, 1 } };
	CHECK(SunlightShare({ 7.0f, 7.0f, 19.0f }) == doctest::Approx(0.0f));
	CHECK(SunlightShare({ 7.125f, 7.0f, 19.0f }) == doctest::Approx(0.5f));
	CHECK(SunlightShare({ 12.0f, 7.0f, 19.0f }) == doctest::Approx(1.0f));
	CHECK(SunlightShare({ 18.9375f, 7.0f, 19.0f }) == doctest::Approx(0.25f));
	CHECK(SunlightShare({ 2.0f, 7.0f, 19.0f }) == doctest::Approx(0.0f));

	const Vec3 early = DirectionToSun(sun, { 7.125f, 7.0f, 19.0f });
	CHECK(early.x == doctest::Approx(early.z));
}

TEST_CASE("night comes within the hour after sunset and leaves in the hour before sunrise")
{
	CHECK(NightShare({ 12.0f, 7.0f, 19.0f }) == doctest::Approx(0.0f));
	CHECK(NightShare({ 19.5f, 7.0f, 19.0f }) == doctest::Approx(0.5f));
	CHECK(NightShare({ 23.0f, 7.0f, 19.0f }) == doctest::Approx(1.0f));
	CHECK(NightShare({ 2.0f, 7.0f, 19.0f }) == doctest::Approx(1.0f));
	CHECK(NightShare({ 6.75f, 7.0f, 19.0f }) == doctest::Approx(0.25f));
}

TEST_CASE("sunlight that comes from below or nowhere leaves the sun at its disc")
{
	CHECK(DirectionToSun({ .disc = { 3, 0, 4 }, .light = { 0, 0, -1 } }, { 12.0f, 7.0f, 19.0f }).z == doctest::Approx(0.8f));
	CHECK(DirectionToSun({ .disc = { 3, 0, 4 }, .light = {} }, { 12.0f, 7.0f, 19.0f }).z == doctest::Approx(0.8f));
}

TEST_CASE("a tint keeps the colour of a light but not its brightness")
{
	const Vec3 dim = TintOf({ 0.1f, 0.2f, 0.3f });
	const Vec3 bright = TintOf({ 0.2f, 0.4f, 0.6f });
	CHECK(dim.x == doctest::Approx(bright.x));
	CHECK(dim.z == doctest::Approx(bright.z));
	CHECK(dim.z > dim.y);
	CHECK(0.2126f * dim.x + 0.7152f * dim.y + 0.0722f * dim.z == doctest::Approx(1.0f));
	CHECK(TintOf({ 0, 0, 0 }) == Vec3{ 1, 1, 1 });
	CHECK(TintOf({ 0, 0, 1 }).z == doctest::Approx(4.0f));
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

TEST_CASE("a lamp takes on the hue of the room's own light and keeps its brightness")
{
	const Vec3 lamp{ 0.65f, 0.84f, 0.85f };
	const Vec3 lit = LitWith(lamp, { 0.22f, 0.21f, 0.19f });
	CHECK(lit.x / lit.y > lamp.x / lamp.y);
	const auto luminance = [](Vec3 color) { return Dot(ToLinear(color), { 0.2126f, 0.7152f, 0.0722f }); };
	CHECK(luminance(lit) == doctest::Approx(luminance(lamp)));
	CHECK(LitWith(lamp, {}).x == doctest::Approx(lamp.x));
	CHECK(LitWith({}, { 0.2f, 0.2f, 0.2f }).x == 0.0f);
}

TEST_CASE("lamps gain strength with the daylight")
{
	CHECK(LampGain(6.0f, 0.0f) == 1.0f);
	CHECK(LampGain(6.0f, 1.0f) == 6.0f);
	CHECK(LampGain(6.0f, 0.5f) == doctest::Approx(3.5f));
	CHECK(LampGain(6.0f, 2.0f) == 6.0f);
}

TEST_CASE("only a low sun reaches into the shade")
{
	CHECK(SunInShade(75.0f) == 0.0f);
	CHECK(SunInShade(45.0f) == doctest::Approx(0.5f));
	CHECK(SunInShade(10.0f) == 1.0f);
	CHECK(SunInShade(-5.0f) == 0.0f);
}

TEST_CASE("only what is solid in a picture of branches counts for its colour")
{
	const std::array<std::array<std::uint8_t, 4>, 3> texels{ { { 80, 90, 100, 255 }, { 0, 0, 0, 0 }, { 100, 110, 120, 200 } } };
	const auto                                       mean = MeanOfSolid(texels);
	CHECK(mean.x == doctest::Approx(90.0f));
	CHECK(mean.z == doctest::Approx(110.0f));
	CHECK(MeanOfSolid({}).y == 0.0f);
}

TEST_CASE("snow on branches tells by the blue in their picture")
{
	const Vec3 snowyFir{ 85, 95, 98 };
	const Vec3 dustedFir{ 54, 59, 44 };
	const Vec3 greenFir{ 47, 49, 31 };
	const Vec3 aspen{ 92, 83, 63 };
	const Vec3 juniper{ 66, 81, 74 };
	const Vec3 twigs{ 123, 117, 107 };
	CHECK(IsSnowy(snowyFir));
	CHECK_FALSE(IsSnowy(dustedFir));
	CHECK_FALSE(IsSnowy(greenFir));
	CHECK_FALSE(IsSnowy(aspen));
	CHECK_FALSE(IsSnowy(juniper));
	CHECK_FALSE(IsSnowy(twigs));
	CHECK_FALSE(IsSnowy({}));
}

TEST_CASE("snow shines on dark branches more than on frosted ones")
{
	CHECK(GainOfSnow({ 85, 95, 98 }) == doctest::Approx(2.11f).epsilon(0.01));
	CHECK(GainOfSnow({ 132, 142, 156 }) == doctest::Approx(1.41f).epsilon(0.01));
	CHECK(GainOfSnow({ 57, 77, 57 }) == 1.0f);
}

TEST_CASE("what lies beyond the game's shadows lets the sun pass, without flickering at the limit")
{
	CHECK(ShadesTheSun(-100.0f, 8000.0f, false));
	CHECK_FALSE(ShadesTheSun(8100.0f, 8000.0f, false));
	CHECK(ShadesTheSun(8100.0f, 8000.0f, true));
	CHECK_FALSE(ShadesTheSun(8500.0f, 8000.0f, true));
}

TEST_CASE("grass is darker than the ground beside it by the sunlight it misses")
{
	const Vec3 white{ 1, 1, 1 };
	const Vec3 noon = GrassShare({ .sun = white, .shadeOnGrass = white * 0.5f, .shadeElsewhere = white * 0.5f, .sunGainElsewhere = 2.0f, .sunHeight = 1.0f });
	CHECK(noon.x == doctest::Approx(0.6f));
	const Vec3 low = GrassShare({ .sun = white, .shadeOnGrass = white * 0.5f, .shadeElsewhere = white * 0.5f, .sunGainElsewhere = 2.0f, .sunHeight = 0.0f });
	CHECK(low.x == 1.0f);
	const Vec3 red = GrassShare({ .sun = { 1, 0, 0 }, .shadeOnGrass = white * 0.5f, .shadeElsewhere = white * 0.5f, .sunGainElsewhere = 2.0f, .sunHeight = 1.0f });
	CHECK(red.x < red.z);
}

TEST_CASE("grass is never brighter than the ground, and not dark without a light")
{
	CHECK(GrassShare({ .shadeOnGrass = { 1, 1, 1 }, .shadeElsewhere = { 0.5f, 0.5f, 0.5f } }).y == 1.0f);
	CHECK(GrassShare({}).y == 1.0f);
	CHECK(GrassShare({ .sun = { 1, 1, 1 }, .sunGainElsewhere = std::numeric_limits<float>::quiet_NaN(), .sunHeight = 1.0f }).y == 1.0f);
}

TEST_CASE("light shines through firs, but hardly through bark")
{
	CHECK(LightThroughLeaves(8.0f) == doctest::Approx(0.5f).epsilon(0.05));
	CHECK(LightThroughLeaves(0.3f) < 0.01f);
	CHECK(LightThroughLeaves(-1.0f) == 0.0f);
	CHECK(LightThroughLeaves(std::numeric_limits<float>::infinity()) == 0.0f);
}

TEST_CASE("the exposure holds still in sunshine and follows the picture at night")
{
	const auto noon = ExposureUnder(75.0f, 1.0f);
	CHECK(noon.high - noon.low == doctest::Approx(0.3f));
	CHECK(ExposureUnder(35.0f, 1.0f).low == noon.low);
	const auto evening = ExposureUnder(15.0f, 1.0f);
	CHECK(evening.low < noon.low - 0.5f);
	CHECK(evening.high > noon.high + 0.5f);
	CHECK(ExposureUnder(75.0f, 0.0f).high == 16.0f);
	CHECK(ExposureUnder(-20.0f, 1.0f).low == -16.0f);
	CHECK(ExposureUnder(5.1f, 1.0f).high == 16.0f);
}
