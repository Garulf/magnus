#pragma once

#include "core/lighting.h"
#include "core/settings.h"
#include "remix/runtime.h"

#include "game_headers.h"

#include <optional>
#include <string>
#include <unordered_map>

namespace magnus
{
	// Drives the runtime's physical sky from the game's clock, sun and cell.
	class SkyBridge
	{
	public:
		SkyBridge(Runtime& runtime, const Settings& settings);

		void Update();

		// 1 in daylight, 0 at night and indoors.
		float Daylight() const { return daylight_; }

		// In game axes. Nothing before the first sky.
		std::optional<Vec3> TowardsSun() const { return towardsSun_; }

		// How bright grass is beside other things, for red, green and blue.
		Vec3 ShareOfGrass() const { return shareOfGrass_; }

	private:
		void MoveSun(RE::Sky& sky);
		void ColorSun(Vec3 gameSunlight, float share);
		void MoveMoon(const RE::Sky& sky);
		void ShowWeather(const RE::Sky& sky);
		void ShowFog(const RE::Sky& sky, Vec3 sunbeams);
		void HideFog();
		void PaintSky(const RE::Sky& sky, Vec3 sunbeams, float night);
		void ShowOption(const std::string& key, std::string value);
		void AdjustSky(std::string settings);
		void EnterPlace(bool interior, bool closed);
		void Expose(float stops);
		void LimitExposure(ExposureRange range);
		void ColorShade(Vec3 tint, float amount);

		Runtime&                 runtime_;
		const Settings&          settings_;
		std::optional<Vec3>      towardsSun_;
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
		std::string              exposureRange_;
		float                    daylight_{ 0.0f };
		Vec3                     shareOfGrass_{ 1.0f, 1.0f, 1.0f };
		std::optional<std::string> skySettings_;
		const char*              weather_{ nullptr };

		std::unordered_map<std::string, std::string> shownOptions_;
	};
}
