#include "scene/sky.h"

#include "log.h"
#include "scene/game.h"

#include <RE/M/Moon.h>
#include <RE/N/NiDirectionalLight.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace magnus
{
	namespace
	{
		constexpr float kSmallestStepDegrees = 0.05f;
		constexpr float kSmallestTintStep = 0.01f;

		// The game's night is as bright under every phase of its moons.
		constexpr float kFullMoon = 0.5f;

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

		bool Differs(Vec3 a, Vec3 b)
		{
			return std::max({ std::fabs(a.x - b.x), std::fabs(a.y - b.y), std::fabs(a.z - b.z) }) >= kSmallestTintStep;
		}

		bool Moved(const SkyAngles& from, const SkyAngles& to)
		{
			return std::fabs(from.elevationDegrees - to.elevationDegrees) >= kSmallestStepDegrees ||
			       std::fabs(from.rotationDegrees - to.rotationDegrees) >= kSmallestStepDegrees;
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
			MoveMoon(*sky);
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
		if (preset != weather_) {
			runtime_.SetOption("rtx.weather.preset", preset);
			log::debug("weather {}", preset);
		}
		weather_ = preset;
	}

	void SkyBridge::MoveSun(RE::Sky& sky)
	{
		if (!sky.currentClimate || !sky.sun || !sky.sun->root)
			return;
		const auto direction = DirectionToSun(game::ToVec3(sky.sun->root->local.translate), ReadDayTimes(sky));
		const auto angles = SkyAnglesFrom(direction, settings_.sunRotationOffset);
		if (sun_ && !Moved(*sun_, angles))
			return;
		runtime_.SetOption("rtx.atmosphere.sunElevation", angles.elevationDegrees);
		runtime_.SetOption("rtx.atmosphere.sunRotation", angles.rotationDegrees);
		log::debug("sun at {:.1f} up, {:.1f} around, hour {:.2f}", angles.elevationDegrees, angles.rotationDegrees, sky.currentGameHour);
		if (const auto* light = sky.sun->light.get()) {
			const auto lit = SkyAnglesFrom(game::ToVec3(light->GetDirectionalLightRuntimeData().worldDir) * -1.0f, settings_.sunRotationOffset);
			log::debug("the game's sunlight comes from {:.1f} up, {:.1f} around", lit.elevationDegrees, lit.rotationDegrees);
		}
		sun_ = angles;
	}

	void SkyBridge::MoveMoon(const RE::Sky& sky)
	{
		if (!sky.root || !sky.masser || !sky.masser->moonMesh || !sky.sun || !sky.sun->light)
			return;
		if (!moonUp_) {
			runtime_.SetOption("rtx.atmosphere.realMoonEnabled", "False");
			runtime_.SetOption("rtx.atmosphere.moon0.phase", kFullMoon);
		}

		const auto direction = game::ToVec3(sky.masser->moonMesh->world.translate - sky.root->world.translate);
		const bool up = direction.z > 0.0f;
		if (moonUp_ != up)
			runtime_.SetOption("rtx.atmosphere.moon0.enabled", up ? "True" : "False");
		moonUp_ = up;
		if (!up)
			return;

		const auto angles = SkyAnglesFrom(direction, settings_.sunRotationOffset);
		if (!moon_ || Moved(*moon_, angles)) {
			runtime_.SetOption("rtx.atmosphere.moon0.elevation", angles.elevationDegrees);
			runtime_.SetOption("rtx.atmosphere.moon0.rotation", angles.rotationDegrees);
			log::debug("moon at {:.1f} up, {:.1f} around", angles.elevationDegrees, angles.rotationDegrees);
			moon_ = angles;
		}

		const Vec3 tint = MoonTint(game::ToVec3(sky.sun->light->GetLightRuntimeData().diffuse));
		if (!moonTint_ || Differs(tint, *moonTint_)) {
			runtime_.SetOption("rtx.atmosphere.moon0.color", std::format("{:.3f}, {:.3f}, {:.3f}", tint.x, tint.y, tint.z).c_str());
			moonTint_ = tint;
		}
	}
}
