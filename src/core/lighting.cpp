#include "core/lighting.h"

#include "core/color.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace magnus
{
	namespace
	{
		constexpr float kDegrees = 180.0f / std::numbers::pi_v<float>;

		// Radiance of a white light at fade 1, tuned in Fallout 4 RTX for the runtime's exposure.
		constexpr float kBaseRadiance = 0.1138f;
		constexpr float kMatchFraction = 0.5f;
		constexpr float kEmitterFraction = 0.025f;
		constexpr float kMinEmitterRadius = 0.5f;

		constexpr float kDarkestLight = 1e-5f;
		constexpr float kStrongestTint = 4.0f;

		float Luminance(Vec3 linear)
		{
			return 0.2126f * linear.x + 0.7152f * linear.y + 0.0722f * linear.z;
		}
	}

	std::optional<SphereEmitter> MatchSphere(const GameLight& light, float intensity)
	{
		const Vec3  linear = ToLinear(light.color);
		const float brightest = std::max({ linear.x, linear.y, linear.z });
		const float strength = light.fade * intensity;
		if (!std::isfinite(strength) || !std::isfinite(light.radius) || !std::isfinite(brightest))
			return std::nullopt;
		if (strength <= 0.0f || light.radius <= 0.0f || brightest <= 0.0f)
			return std::nullopt;

		const float radius = std::max(light.radius * kEmitterFraction, kMinEmitterRadius);
		const float falloff = 1.0f - kMatchFraction * kMatchFraction;
		const float distanceRatio = kMatchFraction * light.radius / radius;
		const float scale = kBaseRadiance * strength * falloff * falloff * distanceRatio * distanceRatio;
		return SphereEmitter{ radius, linear * scale };
	}

	SkyAngles SkyAnglesFrom(Vec3 direction, float rotationOffsetDegrees)
	{
		float rotation = std::fmod(std::atan2(direction.y, direction.x) * kDegrees - rotationOffsetDegrees, 360.0f);
		if (rotation < 0.0f)
			rotation += 360.0f;
		return { std::atan2(direction.z, std::hypot(direction.x, direction.y)) * kDegrees, rotation };
	}

	float SunlightShare(const DayTimes& times)
	{
		constexpr float kHoursToFollow = 0.25f;
		return std::clamp(std::min(times.hour - times.sunrise, times.sunset - times.hour) / kHoursToFollow, 0.0f, 1.0f);
	}

	float NightShare(const DayTimes& times)
	{
		constexpr float kHoursToDark = 1.0f;
		return std::clamp(std::max(times.sunrise - times.hour, times.hour - times.sunset) / kHoursToDark, 0.0f, 1.0f);
	}

	Vec3 DirectionToSun(const GameSun& sun, const DayTimes& times)
	{
		constexpr float kHours = 24.0f;
		constexpr Vec3  kZenith{ 0, 0, 1 };

		const bool day = times.hour > times.sunrise && times.hour < times.sunset;
		if (day) {
			const Vec3  disc = Normalize(sun.disc, kZenith);
			const float share = sun.light.z > 0.0f ? SunlightShare(times) : 0.0f;
			return Normalize(disc * (1.0f - share) + Normalize(sun.light, disc) * share, kZenith);
		}

		const float night = kHours - (times.sunset - times.sunrise);
		const float sinceSunset = std::fmod(times.hour - times.sunset + kHours, kHours);
		const float angle = std::numbers::pi_v<float> * (night > 0.0f ? std::clamp(sinceSunset / night, 0.0f, 1.0f) : 0.0f);
		return Normalize({ -std::cos(angle), 0.0f, -std::sin(angle) }, kZenith);
	}

	float LampGain(float gainByDay, float daylight)
	{
		return std::lerp(1.0f, gainByDay, std::clamp(daylight, 0.0f, 1.0f));
	}

	Vec3 LitWith(Vec3 lamp, Vec3 ambient)
	{
		const float own = Luminance(ToLinear(lamp));
		const float together = Luminance(ToLinear(lamp + ambient));
		if (!std::isfinite(together) || own <= kDarkestLight || together <= kDarkestLight)
			return lamp;
		return (lamp + ambient) * ToDisplay(own / together);
	}

	float SunInShade(float sunElevationDegrees)
	{
		constexpr float kHigh = 60.0f;
		constexpr float kLow = 30.0f;
		return sunElevationDegrees > 0.0f ? std::clamp((kHigh - sunElevationDegrees) / (kHigh - kLow), 0.0f, 1.0f) : 0.0f;
	}

	Vec3 GrassShare(const MeadowLight& light)
	{
		const float height = std::clamp(light.sunHeight, 0.0f, 1.0f);
		const Vec3  onGrass = light.sun * height + light.shadeOnGrass;
		const Vec3  elsewhere = light.sun * (height * light.sunGainElsewhere) + light.shadeElsewhere;
		const auto  share = [](float grass, float ground) {
			const float ratio = grass / ground;
			return ground > 0.0f && std::isfinite(ratio) ? std::clamp(ratio, 0.0f, 1.0f) : 1.0f;
		};
		return { share(onGrass.x, elsewhere.x), share(onGrass.y, elsewhere.y), share(onGrass.z, elsewhere.z) };
	}

	ExposureRange ExposureUnder(float sunElevationDegrees, float daylight)
	{
		// Measured in the village at noon and in the morning, against the game's own picture.
		constexpr float     kSunshine = 0.3f;
		constexpr float     kLeeway = 0.15f;
		constexpr float     kLow = 5.0f;
		constexpr float     kHigh = 30.0f;
		const ExposureRange free;
		if (!std::isfinite(sunElevationDegrees) || !std::isfinite(daylight))
			return free;
		const float hold = std::clamp((sunElevationDegrees - kLow) / (kHigh - kLow), 0.0f, 1.0f) * std::clamp(daylight, 0.0f, 1.0f);
		if (hold <= 0.0f)
			return free;
		const float reach = kLeeway / (hold * hold);
		return { std::max(kSunshine - reach, free.low), std::min(kSunshine + reach, free.high) };
	}

	float LightThroughLeaves(float rollOff)
	{
		// For a picture of middling brightness, averaged over all directions of the light.
		constexpr float kMost = 0.8f;
		if (!std::isfinite(rollOff) || rollOff <= 0.0f)
			return 0.0f;
		const float reach = rollOff / (1.0f + rollOff);
		return kMost * reach * reach * reach * reach;
	}

	Vec3 MeanOfSolid(std::span<const std::array<std::uint8_t, 4>> texels)
	{
		constexpr std::uint8_t kSolid = 100;
		Vec3                   sum{};
		float                  count = 0.0f;
		for (const auto& [red, green, blue, opacity] : texels) {
			if (opacity < kSolid)
				continue;
			sum = sum + Vec3{ static_cast<float>(red), static_cast<float>(green), static_cast<float>(blue) };
			++count;
		}
		return count > 0.0f ? sum * (1.0f / count) : Vec3{};
	}

	bool IsSnowy(Vec3 meanColor)
	{
		constexpr float kBlueOfSnow = 0.9f;
		constexpr float kRedOfSnow = 0.85f;
		return meanColor.y > meanColor.x && meanColor.x >= meanColor.y * kRedOfSnow && meanColor.z >= meanColor.y * kBlueOfSnow;
	}

	float GainOfSnow(Vec3 meanColor)
	{
		constexpr float kShown = 200.0f;
		constexpr float kMost = 3.0f;
		return IsSnowy(meanColor) ? std::clamp(kShown / meanColor.y, 1.0f, kMost) : 1.0f;
	}

	bool ShadesTheSun(float distance, float limit, bool didBefore)
	{
		constexpr float kSlack = 0.05f;
		return distance < limit * (didBefore ? 1.0f + kSlack : 1.0f);
	}

	Vec3 TintOf(Vec3 gameLight)
	{
		const Vec3  linear = ToLinear(gameLight);
		const float luminance = Luminance(linear);
		if (!std::isfinite(luminance) || luminance <= kDarkestLight)
			return { 1, 1, 1 };
		const auto tint = [luminance](float channel) { return std::min(channel / luminance, kStrongestTint); };
		return { tint(linear.x), tint(linear.y), tint(linear.z) };
	}

	float VerticalFovDegrees(float frustumTop, float frustumBottom)
	{
		return (std::atan(frustumTop) - std::atan(frustumBottom)) * kDegrees;
	}

	float HandsFovDegrees(float worldVerticalFov, float worldSetting, float handsSetting)
	{
		const auto usable = [](float degrees) { return degrees > 1.0f && degrees < 179.0f; };
		if (!usable(worldVerticalFov) || !usable(worldSetting) || !usable(handsSetting))
			return worldVerticalFov;
		const auto slope = [](float degrees) { return std::tan(degrees / kDegrees / 2.0f); };
		return 2.0f * kDegrees * std::atan(slope(worldVerticalFov) * slope(handsSetting) / slope(worldSetting));
	}
}
