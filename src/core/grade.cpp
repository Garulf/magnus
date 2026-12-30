#include "core/grade.h"

#include "core/color.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kStrongest = 8.0f;
		constexpr Vec3  kLuminance{ 0.2126f, 0.7152f, 0.0722f };
		constexpr Vec3  kGrey{ 1.0f, 1.0f, 1.0f };

		// The game stretches a picture that its even ambient light has made flat. Traced light needs less of that.
		constexpr float kContrastKept = 0.65f;

		// Below this the runtime leaves nothing of a tint that could be made up for.
		constexpr float kLeastSaturation = 0.05f;

		float Usable(float value, float high, float neutral)
		{
			return std::isfinite(value) ? std::clamp(value, 0.0f, high) : neutral;
		}

		Vec3 Usable(Vec3 color)
		{
			return { Usable(color.x, 1.0f, 1.0f), Usable(color.y, 1.0f, 1.0f), Usable(color.z, 1.0f, 1.0f) };
		}

		Vec3 NotNegative(Vec3 color)
		{
			return { std::max(color.x, 0.0f), std::max(color.y, 0.0f), std::max(color.z, 0.0f) };
		}

		Vec3 TintBeforeSaturation(Vec3 tint, float amount, float saturation)
		{
			const Vec3 tintedGrey = ToLinear(kGrey * (1.0f - amount) + tint * amount);
			const Vec3 wanted = (tintedGrey - kGrey * (1.0f - amount)) * (1.0f / amount);
			const Vec3 colorless = kGrey * Dot(wanted, kLuminance);
			return NotNegative(colorless + (wanted - colorless) * (1.0f / std::max(saturation, kLeastSaturation)));
		}
	}

	Grade ForLinearLight(const Grade& game)
	{
		Grade linear;
		linear.saturation = Usable(game.saturation, kStrongest, 1.0f);
		linear.brightness = std::pow(Usable(game.brightness, kStrongest, 1.0f), kDisplayGamma);
		linear.contrast = std::lerp(1.0f, Usable(game.contrast, kStrongest, 1.0f), kContrastKept);
		linear.tintAmount = Usable(game.tintAmount, 1.0f, 0.0f);
		if (linear.tintAmount > 0.0f)
			linear.tint = TintBeforeSaturation(Usable(game.tint), linear.tintAmount, linear.saturation);
		return linear;
	}
}
