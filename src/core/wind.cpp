#include "core/wind.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace magnus
{
	namespace
	{
		constexpr float kStrongestWind = 60.0f;
		constexpr float kTimerSteps = 600.0f;

		float BendOf(const SceneVertex& vertex)
		{
			const float alpha = static_cast<float>(vertex.color >> 24) / 255.0f;
			return alpha * alpha / 2.0f;
		}
	}

	BladeBend FitBend(std::span<const SceneVertex> vertices)
	{
		if (vertices.empty())
			return {};
		const auto count = static_cast<double>(vertices.size());
		double     meanHeight = 0.0;
		double     meanBend = 0.0;
		for (const auto& vertex : vertices) {
			meanHeight += vertex.position[2] / count;
			meanBend += BendOf(vertex) / count;
		}
		double spread = 0.0;
		double together = 0.0;
		for (const auto& vertex : vertices) {
			const double height = vertex.position[2] - meanHeight;
			spread += height * height;
			together += height * (BendOf(vertex) - meanBend);
		}
		const double perHeight = spread > 0.0 ? together / spread : 0.0;
		const double atGround = meanBend - perHeight * meanHeight;
		if (!std::isfinite(perHeight) || !std::isfinite(atGround))
			return {};
		return { static_cast<float>(atGround), static_cast<float>(perHeight) };
	}

	float GrassWindStrength(float windSpeed, const GrassWindSettings& settings)
	{
		if (!std::isfinite(windSpeed))
			return 0.0f;
		const float strength = std::lerp(settings.weakest, settings.strongest, std::clamp(windSpeed, 0.0f, 1.0f));
		return std::clamp(strength, 0.0f, kStrongestWind) * settings.multiplier;
	}

	float GrassWindTime(float shaderTimer, float wavePeriod)
	{
		return shaderTimer / kTimerSteps * 2.0f * std::numbers::pi_v<float> * wavePeriod;
	}

	LeafFlutter FlutterOf(const TreeWind& tree)
	{
		constexpr float kStepsPerSecond = 6.0f;
		constexpr float kTurnsPerStep = 0.1f;
		// The game lays a second wave with a tenth of the height over the first.
		constexpr float kBothWaves = 1.1f;

		const float turns = tree.frequency * tree.magnitude * tree.seconds * kStepsPerSecond * kTurnsPerStep;
		if (!std::isfinite(turns) || !std::isfinite(tree.amplitude))
			return {};
		return { std::fmod(turns, 1.0f) * 2.0f * std::numbers::pi_v<float>, std::max(tree.amplitude, 0.0f) * kBothWaves };
	}

	float FadeToStill(float distance, float reach)
	{
		constexpr float kStartsAt = 0.75f;
		return reach > 0.0f ? std::clamp((reach - distance) / (reach * (1.0f - kStartsAt)), 0.0f, 1.0f) : 0.0f;
	}
}
