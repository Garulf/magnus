#include "core/color.h"
#include "core/grade.h"

#include <doctest/doctest.h>
#include <limits>

using namespace magnus;

namespace
{
	constexpr Vec3 kLuminance{ 0.2126f, 0.7152f, 0.0722f };

	// The colour that the runtime gives a white surface: tint first, then saturation, then brightness.
	Vec3 RuntimeWhite(const Grade& grade)
	{
		const Vec3 white{ 1, 1, 1 };
		const Vec3 tinted = white * (1.0f - grade.tintAmount) + grade.tint * grade.tintAmount;
		const Vec3 colorless = white * Dot(tinted, kLuminance);
		return (colorless + (tinted - colorless) * grade.saturation) * grade.brightness;
	}
}

TEST_CASE("a neutral grade stays neutral")
{
	const auto grade = ForLinearLight({});
	CHECK(grade.saturation == 1.0f);
	CHECK(grade.brightness == doctest::Approx(1.0f));
	CHECK(grade.contrast == doctest::Approx(1.0f));
	CHECK(grade.tintAmount == 0.0f);
}

TEST_CASE("a grey surface gets the game's morning gold on the screen")
{
	const Grade morning{ .saturation = 1.5f, .brightness = 1.15f, .contrast = 1.0f, .tint = { 0.94f, 0.84f, 0.44f }, .tintAmount = 0.42f };
	const Vec3  shown = RuntimeWhite(ForLinearLight(morning));
	const Vec3  wanted = ToLinear(Vec3{ 1, 1, 1 } * (0.58f * 1.15f) + morning.tint * (0.42f * 1.15f));
	CHECK(shown.x == doctest::Approx(wanted.x).epsilon(0.01));
	CHECK(shown.y == doctest::Approx(wanted.y).epsilon(0.01));
	CHECK(shown.z == doctest::Approx(wanted.z).epsilon(0.01));
}

TEST_CASE("contrast is softened towards none")
{
	CHECK(ForLinearLight({ .contrast = 1.5f }).contrast == doctest::Approx(1.325f));
	CHECK(ForLinearLight({ .contrast = 0.5f }).contrast == doctest::Approx(0.675f));
}

TEST_CASE("broken grade values are neutral")
{
	constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
	const auto grade = ForLinearLight({ kNan, kNan, kNan, { kNan, kNan, kNan }, kNan });
	CHECK(grade.saturation == 1.0f);
	CHECK(grade.brightness == doctest::Approx(1.0f));
	CHECK(grade.contrast == doctest::Approx(1.0f));
	CHECK(grade.tintAmount == 0.0f);

	const auto colorless = ForLinearLight({ .saturation = 0.0f, .tint = { 1.0f, 0.0f, 0.0f }, .tintAmount = 1.0f });
	CHECK(std::isfinite(colorless.tint.x));
	CHECK(colorless.tint.y >= 0.0f);
}
