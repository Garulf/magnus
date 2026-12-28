#pragma once

#include "core/lighting.h"
#include "core/settings.h"
#include "remix/runtime.h"

#include "game_headers.h"

#include <optional>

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
		void ShowWeather(const RE::Sky& sky);
		void EnterPlace(bool interior, bool closed);

		Runtime&                 runtime_;
		const Settings&          settings_;
		std::optional<SunAngles> sun_;
		std::optional<bool>      interior_;
		std::optional<bool>      closed_;
		const char*              weather_{ nullptr };
	};
}
