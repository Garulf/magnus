#include "core/effect.h"

#include "core/color.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kFaintest = 1.0f / 64.0f;
		constexpr float kBrightest = 64.0f;

		bool Contains(std::string_view text, std::string_view word)
		{
			const auto same = [](unsigned char a, unsigned char b) { return std::tolower(a) == b; };
			return !std::ranges::search(text, word, same).empty();
		}

		bool ContainsAny(std::string_view text, std::span<const std::string_view> words)
		{
			return std::ranges::any_of(words, [text](std::string_view word) { return Contains(text, word); });
		}

		std::uint32_t Scale(std::uint32_t channel, float factor)
		{
			return static_cast<std::uint32_t>(std::lround(std::clamp(static_cast<float>(channel) * factor, 0.0f, 255.0f)));
		}

		std::uint32_t Tint(std::uint32_t argb, Vec3 tint, float opacity)
		{
			return Scale(argb >> 24, opacity) << 24 | Scale(argb >> 16 & 0xFF, tint.x) << 16 |
			       Scale(argb >> 8 & 0xFF, tint.y) << 8 | Scale(argb & 0xFF, tint.z);
		}

		Vec3 ToVector(const float (&v)[3])
		{
			return { v[0], v[1], v[2] };
		}
	}

	float Falloff::At(float cosine) const
	{
		if (startCosine == stopCosine)
			return startOpacity;
		const float share = std::clamp((cosine - startCosine) / (stopCosine - startCosine), 0.0f, 1.0f);
		return std::lerp(startOpacity, stopOpacity, share * share * (3.0f - 2.0f * share));
	}

	float OpacityLineOf(std::span<const SceneVertex> vertices, const EffectState& state)
	{
		constexpr float kSteps = 16.0f;
		// An effect that is just appearing will not stay as faint as it is now.
		constexpr float kFaintest = 0.5f;
		float           sum = 0.0f;
		float           seen = 0.0f;
		for (const auto& vertex : vertices) {
			const float opacity = static_cast<float>(vertex.color >> 24) / 255.0f;
			sum += opacity;
			seen += opacity > 0.0f ? 1.0f : 0.0f;
		}
		const float own = seen > 0.0f ? sum / seen : 1.0f;
		const float facing = state.falloff ? std::max(state.falloff->At(1.0f), state.falloff->At(0.0f)) : 1.0f;
		return std::clamp(std::round(own * facing * std::max(state.opacity, kFaintest) * kSteps), 1.0f, kSteps) / kSteps;
	}

	void AnimateEffect(std::span<const SceneVertex> rest, const EffectState& state, Vec3 eye, std::span<SceneVertex> out)
	{
		for (std::size_t i = 0; i < rest.size(); ++i) {
			const auto& source = rest[i];
			float       opacity = state.opacity;
			if (state.falloff) {
				const auto towardsEye = Normalize(eye - ToVector(source.position), { 0, 0, 1 });
				opacity *= state.falloff->At(std::abs(Dot(Normalize(ToVector(source.normal), { 0, 0, 1 }), towardsEye)));
			}
			out[i].color = Tint(source.color, state.tint, opacity);
			for (std::size_t axis = 0; axis < 2; ++axis)
				out[i].texcoord[axis] = source.texcoord[axis] * state.textureScale[axis] + state.textureOffset[axis];
		}
	}

	SplitBrightness::SplitBrightness(float brightness)
	{
		const float usable = std::isfinite(brightness) ? std::clamp(brightness, 0.0f, kBrightest) : 0.0f;
		intensity = std::exp2(std::ceil(std::log2(std::max(usable, kFaintest))));
		tint = ToDisplay(usable / intensity);
	}

	bool IsHotSurface(std::string_view shape)
	{
		static constexpr std::string_view kNames[]{ "glowadd" };
		return ContainsAny(shape, kNames);
	}

	void Lift(std::span<SceneVertex> vertices, float height)
	{
		for (auto& vertex : vertices) {
			for (std::size_t axis = 0; axis < 3; ++axis)
				vertex.position[axis] += vertex.normal[axis] * height;
		}
	}

	bool OnlyFakesLight(std::string_view shape, std::string_view texture, bool falloff, bool soft)
	{
		static constexpr std::string_view kStandIns[]{ "beam", "godray", "lightray", "sunray", "lightshaft", "sunshaft", "lightcone",
			"volumetric", "flare", "halo", "mist", "fog", "cloud" };
		static constexpr std::string_view kGlowSprites[]{ "glowfill", "glowsoft", "glowspot", "glowcard", "glowsprite" };
		static constexpr std::string_view kGlow[]{ "glow" };

		if (IsHotSurface(shape))
			return false;
		if (ContainsAny(shape, kStandIns) || ContainsAny(texture, kStandIns) || ContainsAny(texture, kGlowSprites))
			return true;
		return (falloff || soft) && (ContainsAny(shape, kGlow) || ContainsAny(texture, kGlow));
	}
}
