#include "core/gloss.h"

#include <doctest/doctest.h>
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
