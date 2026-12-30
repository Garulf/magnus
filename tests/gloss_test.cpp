#include "core/gloss.h"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>

using namespace magnus;

TEST_CASE("a higher specular power makes the glossy parts smoother")
{
	const auto wood = GlossFrom(20.0f, 0.8f);
	const auto steel = GlossFrom(200.0f, 0.8f);
	CHECK(wood.dull == 0.8f);
	CHECK(steel.shiny == doctest::Approx(0.3155f).epsilon(1e-3));
	CHECK(steel.shiny < wood.shiny);
	CHECK(wood.Varies());
}

TEST_CASE("a surface never gets duller than its plain roughness")
{
	CHECK_FALSE(GlossFrom(0.0f, 0.8f).Varies());
	CHECK_FALSE(GlossFrom(50.0f, 0.1f).Varies());
	CHECK_FALSE(GlossFrom(std::numeric_limits<float>::quiet_NaN(), 0.8f).Varies());
}

TEST_CASE("a highlight is as bright however sharp it is")
{
	const auto middle = [](const Highlight& highlight) { return highlight.reflectivity.y / (4.0f * std::pow(highlight.roughness, 4.0f)); };
	CHECK(middle(HighlightFrom({ .power = 30.0f }, 0.8f)) == doctest::Approx(0.8f));
	CHECK(middle(HighlightFrom({ .power = 200.0f }, 0.8f)) == doctest::Approx(0.8f));
	CHECK(middle(HighlightFrom({ .power = 200.0f, .strength = 0.5f }, 0.8f)) == doctest::Approx(0.4f));
}

TEST_CASE("a highlight is sharper than the plain gloss of the same surface")
{
	CHECK(HighlightFrom({ .power = 30.0f }, 0.8f).roughness < GlossFrom(30.0f, 0.8f).shiny);
}

TEST_CASE("a highlight keeps its colour and mirrors half the light at most")
{
	const auto golden = HighlightFrom({ .power = 1.0f, .strength = 9.0f, .color = { 1.0f, 0.5f, 0.0f } }, 0.8f);
	CHECK(golden.reflectivity.x == doctest::Approx(0.5f));
	CHECK(golden.reflectivity.y < golden.reflectivity.x);
	CHECK(golden.reflectivity.z == 0.0f);
	CHECK(HighlightFrom({ .strength = -1.0f }, 0.8f).reflectivity.x == 0.0f);
	CHECK(HighlightFrom({ .strength = std::numeric_limits<float>::quiet_NaN() }, 0.8f).reflectivity.x == 0.0f);
}
