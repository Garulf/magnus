#pragma once

#include "core/lighting.h"
#include "core/settings.h"
#include "remix/runtime.h"

#include "game_headers.h"

#include <optional>
#include <string>

namespace magnus
{
	// Drives the runtime's physical sky from the game's clock, sun and cell.
	class SkyBridge
	{
	public:
		SkyBridge(Runtime& runtime, const Settings& settings);

		void Update();

	private:
		void MoveSun(RE::Sky& sky);
		void ColorSun(Vec3 gameSunlight, float share);
		void MoveMoon(const RE::Sky& sky);
		void ShowWeather(const RE::Sky& sky);
		void ShowFog(const RE::Sky& sky);
		void AdjustSky(std::string settings);
		void EnterPlace(bool interior, bool closed);
		void Expose(float stops);
		void ColorShade(Vec3 tint, float amount);

		Runtime&                 runtime_;
		const Settings&          settings_;
		std::optional<SkyAngles> sun_;
		std::optional<SkyAngles> moon_;
		std::optional<bool>      moonUp_;
		std::optional<Vec3>      moonTint_;
		std::optional<bool>      interior_;
		std::optional<Vec3>      sunTint_;
		float                    sunTintShare_{ 0.0f };
		std::optional<Vec3>      shadeTint_;
		float                    shadeAmount_{ 0.0f };
		std::optional<float>     exposure_;
		std::optional<std::string> skySettings_;
		const char*              weather_{ nullptr };
	};
}
