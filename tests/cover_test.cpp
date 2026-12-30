#include "core/cover.h"

#include <doctest/doctest.h>

#include <limits>

using namespace magnus;

TEST_CASE("moss lies from the slope that the game's falloff gives")
{
	const auto rule = CoverRuleFrom({ .falloffScale = 0.4f, .falloffBias = 0.2f, .noiseTiling = 0.01f, .leastFacing = 0.5f });
	CHECK(rule.threshold == doctest::Approx(0.6f));
	CHECK(rule.noiseAmount == doctest::Approx(0.2f));
	CHECK(rule.tilesPerUnit == 0.01f);
}

TEST_CASE("only what faces straight up is covered at the highest facing")
{
	const auto rule = CoverRuleFrom({ .falloffScale = 1.0f, .falloffBias = 0.3f, .leastFacing = 1.0f });
	CHECK(rule.threshold == 1.0f);
	CHECK(rule.noiseAmount == 0.0f);
}

TEST_CASE("a cover's own picture keeps its size beside the noise")
{
	CHECK(PictureTiling(0.01f, 0.02f) == doctest::Approx(0.5f));
	CHECK(PictureTiling(0.01f, 0.0f) == 1.0f);
	CHECK(PictureTiling(-1.0f, 0.02f) == 1.0f);
}

TEST_CASE("a broken cover shows nowhere")
{
	CHECK(CoverRuleFrom({ .falloffScale = std::numeric_limits<float>::quiet_NaN() }).threshold > 1.0f);
	CHECK(CoverRuleFrom({ .noiseTiling = std::numeric_limits<float>::infinity() }).noiseAmount == 0.0f);
}
