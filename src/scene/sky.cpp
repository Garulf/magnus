#include "scene/sky.h"

#include "scene/game.h"

#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kSmallestSunStep = 0.05f;

		// Turns off sun, moon and stars, so that gaps in a closed room's walls let no daylight in.
		constexpr const char* kNoDaylight = "sunIlluminance*=0, 0, 0;nightGainStops=0;moonlightGainStops=-16;starGainStops=-16;";

		DayTimes ReadDayTimes(RE::Sky& sky)
		{
			return {
				sky.currentGameHour,
				(sky.GetSunriseBegin() + sky.GetSunriseEnd()) / 2.0f,
				(sky.GetSunsetBegin() + sky.GetSunsetEnd()) / 2.0f
			};
		}

		// The names of the weather presets that come with the runtime.
		const char* PresetFor(const RE::TESWeather* weather)
		{
			using Flag = RE::TESWeather::WeatherDataFlag;
			if (!weather)
				return "Clear";
			const auto& flags = weather->data.flags;
			if (flags.any(Flag::kRainy))
				return "Storm";
			if (flags.any(Flag::kSnow, Flag::kCloudy))
				return "Overcast";
			return "Clear";
		}

		bool Moved(const SunAngles& from, const SunAngles& to)
		{
			return std::fabs(from.elevationDegrees - to.elevationDegrees) >= kSmallestSunStep ||
			       std::fabs(from.rotationDegrees - to.rotationDegrees) >= kSmallestSunStep;
		}
	}

	SkyBridge::SkyBridge(Runtime& runtime, const Settings& settings) :
		runtime_(runtime), settings_(settings)
	{}

	void SkyBridge::Update()
	{
		const auto* player = RE::PlayerCharacter::GetSingleton();
		const auto* cell = player ? player->GetParentCell() : nullptr;
		if (!cell)
			return;
		const bool interior = cell->IsInteriorCell();
		const bool showsSky = cell->cellFlags.any(RE::TESObjectCELL::Flag::kShowSky);
		EnterPlace(interior, interior && !showsSky && settings_.closedInteriorsDark);
		auto* sky = RE::Sky::GetSingleton();
		if (sky && (!interior || showsSky)) {
			MoveSun(*sky);
			ShowWeather(*sky);
		}
	}

	void SkyBridge::EnterPlace(bool interior, bool closed)
	{
		if (interior_ != interior) {
			runtime_.SetGameValue("__sky.interior", interior ? "1" : "0");
			// Exposure darkens a night, but a dim room should not turn into one.
			runtime_.SetGameValue("__sky.nightCompensation", interior ? "0" : "1");
		}
		if (closed_ != closed)
			runtime_.SetGameValue("__sky.settings", closed ? kNoDaylight : "");
		interior_ = interior;
		closed_ = closed;
	}

	void SkyBridge::ShowWeather(const RE::Sky& sky)
	{
		const char* preset = PresetFor(sky.currentWeather);
		if (preset != weather_)
			runtime_.SetOption("rtx.weather.preset", preset);
		weather_ = preset;
	}

	void SkyBridge::MoveSun(RE::Sky& sky)
	{
		if (!sky.currentClimate || !sky.sun || !sky.sun->root)
			return;
		const auto direction = DirectionToSun(game::ToVec3(sky.sun->root->local.translate), ReadDayTimes(sky));
		const auto angles = SunAnglesFrom(direction, settings_.sunRotationOffset);
		if (sun_ && !Moved(*sun_, angles))
			return;
		runtime_.SetOption("rtx.atmosphere.sunElevation", angles.elevationDegrees);
		runtime_.SetOption("rtx.atmosphere.sunRotation", angles.rotationDegrees);
		sun_ = angles;
	}
}
