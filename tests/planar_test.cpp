#include "common/planar.h"

#include <doctest/doctest.h>

using namespace magnus::tools;

namespace
{
	struct Yuv
	{
		int y, u, v;
	};

	Yuv ConvertPlain(Rgb color)
	{
		const auto planar = ToPlanar(std::vector<Rgb>(4, color), 2, 2);
		REQUIRE(planar.size() == 6);
		const auto byte = [&](int i) { return static_cast<int>(static_cast<unsigned char>(planar[static_cast<std::size_t>(i)])); };
		CHECK(byte(0) == byte(3));
		return { byte(0), byte(4), byte(5) };
	}

	void CheckColor(Rgb color, Yuv expected)
	{
		const auto got = ConvertPlain(color);
		CHECK(got.y == expected.y);
		CHECK(got.u == expected.u);
		CHECK(got.v == expected.v);
	}
}

TEST_CASE("video colours are those of BT.709")
{
	CheckColor({ 0, 0, 0 }, { 16, 128, 128 });
	CheckColor({ 255, 255, 255 }, { 235, 128, 128 });
	CheckColor({ 255, 0, 0 }, { 63, 102, 240 });
	CheckColor({ 0, 0, 255 }, { 32, 240, 118 });
}

TEST_CASE("each block of four pixels has its own colour")
{
	std::vector<Rgb> pixels(8, Rgb{ 0, 0, 0 });
	pixels[2] = pixels[3] = pixels[6] = pixels[7] = { 255, 0, 0 };
	const auto planar = ToPlanar(pixels, 4, 2);
	REQUIRE(planar.size() == 12);
	CHECK(static_cast<unsigned char>(planar[10]) == 128);
	CHECK(static_cast<unsigned char>(planar[11]) == 240);
}
