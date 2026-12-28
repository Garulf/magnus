#include "core/hash.h"

#include <doctest/doctest.h>

using namespace magnus;

TEST_CASE("hashes depend on content, length and seed")
{
	CHECK(HashText("textures/a.dds") == HashText("textures/a.dds"));
	CHECK(HashText("textures/a.dds") != HashText("textures/b.dds"));
	CHECK(HashText("a", 1) != HashText("a", 2));

	const char zeros[4]{};
	CHECK(HashBytes(zeros, 2) != HashBytes(zeros, 3));
}
