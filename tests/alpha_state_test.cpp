#include "core/alpha_state.h"

#include <doctest/doctest.h>

using namespace magnus;

TEST_CASE("the flags of ordinary foliage give a greater-than test")
{
	const auto state = DecodeAlpha(4844, 128);
	CHECK(state.test);
	CHECK(state.threshold == 128);
	CHECK(state.compare == 4);
	CHECK_FALSE(state.blend);
}

TEST_CASE("the flags of ordinary glass give source alpha over inverse source alpha")
{
	const auto state = DecodeAlpha(4333, 0);
	CHECK(state.blend);
	CHECK(state.source == 6);
	CHECK(state.destination == 7);
	CHECK_FALSE(state.test);
}

TEST_CASE("no flags mean an opaque surface, whatever the threshold")
{
	CHECK(DecodeAlpha(0, 200) == AlphaState{});
}
