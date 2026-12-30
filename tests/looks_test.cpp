#include "common/looks.h"

#include <doctest/doctest.h>

#include <sstream>

using namespace magnus::tools;

namespace
{
	constexpr auto kFile = R"(
# comment
[day]
usual: sun = 1 | sky = 8, 8, 8
warm :sun=2

[night]
usual: lamps = 3
)";
}

TEST_CASE("looks are read from their own section only")
{
	std::istringstream text(kFile);
	const auto         looks = ReadLooks(text, "day");
	REQUIRE(looks.size() == 2);
	CHECK(looks[0].name == "usual");
	REQUIRE(looks[0].settings.size() == 2);
	CHECK(looks[0].settings[1].first == "sky");
	CHECK(looks[0].settings[1].second == "8, 8, 8");
	CHECK(looks[1].name == "warm");
	CHECK(looks[1].settings[0].second == "2");
}

TEST_CASE("an unknown section has no looks")
{
	std::istringstream text(kFile);
	CHECK(ReadLooks(text, "cave").empty());
}

TEST_CASE("undoing a look puts back only what it changed")
{
	const Look usual{ "usual", { { "sun", "1" }, { "sky", "8" } } };
	const auto undone = Undo({ "warm", { { "sun", "2" } } }, usual);
	REQUIRE(undone.settings.size() == 1);
	CHECK(undone.settings[0].first == "sun");
	CHECK(undone.settings[0].second == "1");
}
