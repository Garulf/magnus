#include "scene/sky.h"

#include "core/fog.h"
#include "log.h"
#include "scene/game.h"

#include <RE/M/Moon.h>
#include <RE/N/NiDirectionalLight.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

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
			if (!interior) {
				ShowFog(*sky);
				const float night = NightShare(ReadDayTimes(*sky));
				Expose(std::lerp(settings_.dayExposure, settings_.nightExposure, night));
				ColorShade(TintOf(game::ToVec3(sky->skyColor[RE::TESWeather::ColorTypes::kAmbient])), 1.0f);
			}
		}
	}

	void SkyBridge::EnterPlace(bool interior, bool closed)
	{
		if (interior_ != interior) {
			runtime_.SetGameValue("__sky.interior", interior ? "1" : "0");
			// Exposure darkens a night, but a dim room should not turn into one.
			runtime_.SetGameValue("__sky.nightCompensation", interior ? "0" : "1");
		}
		if (interior) {
			AdjustSky(closed ? kNoDaylight : "");
			Expose(settings_.interiorExposure);
			ColorShade({ 1, 1, 1 }, 0.0f);
		}
		interior_ = interior;
	}

	void SkyBridge::Expose(float stops)
	{
		if (exposure_ && std::fabs(stops - *exposure_) < kSmallestTintStep)
			return;
		runtime_.SetGameValue("__sky.exposureBias", std::format("{:.2f}", stops).c_str());
		log::debug("exposure {:.2f} stops", stops);
		exposure_ = stops;
	}

	void SkyBridge::ColorShade(Vec3 tint, float amount)
	{
		if (shadeTint_ && !Differs(tint, *shadeTint_) && shadeAmount_ == amount)
			return;
		runtime_.SetGameValue("__sky.shadeLight", std::format("{:.3f} {:.3f} {:.3f} {:.1f}", tint.x, tint.y, tint.z, amount).c_str());
		log::debug("shade tint ({:.2f}, {:.2f}, {:.2f}), amount {:.1f}", tint.x, tint.y, tint.z, amount);
		shadeTint_ = tint;
		shadeAmount_ = amount;
	}

	void SkyBridge::AdjustSky(std::string settings)
	{
		if (skySettings_ == settings)
			return;
		runtime_.SetGameValue("__sky.settings", settings.c_str());
		log::debug("sky settings {}", settings);
		skySettings_ = std::move(settings);
	}

	void SkyBridge::ShowFog(const RE::Sky& sky)
	{
		using Color = RE::TESWeather::ColorTypes;
		constexpr float kClearestAirMeters = 20000.0f;
		constexpr float kFarthestClearMeters = 5.0f;
		constexpr float kStepMeters = 10.0f;

		const auto haze = settings_.fog ? MatchFog({ sky.fogNear, sky.fogFar, sky.fogPower, sky.fogClamp }) : std::nullopt;
		if (!haze) {
			AdjustSky({});
			return;
		}
		const Vec3 tint = FogTint(game::ToVec3(sky.skyColor[Color::kFogFar]));
		// The presets' own haze would add to the game's.
		AdjustSky(std::format("fogVisibilityMeters={:.0f};fogNearFadeMeters={:.0f};fogTint={:.2f}, {:.2f}, {:.2f};aerosolDensity=base;fogAlbedo=base;",
			std::round(std::clamp(haze->visibilityMeters, kStepMeters, kClearestAirMeters) / kStepMeters) * kStepMeters, std::min(haze->clearMeters, kFarthestClearMeters), tint.x, tint.y, tint.z));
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
		const auto  times = ReadDayTimes(sky);
		const auto* light = sky.sun->light.get();
		GameSun     sun{ .disc = game::ToVec3(sky.sun->root->local.translate) };
		if (light) {
			sun.light = game::ToVec3(light->GetDirectionalLightRuntimeData().worldDir) * -1.0f;
			ColorSun(game::ToVec3(light->GetLightRuntimeData().diffuse), SunlightShare(times));
		}
		const auto angles = SkyAnglesFrom(DirectionToSun(sun, times), settings_.sunRotationOffset);
		if (sun_ && !Moved(*sun_, angles))
			return;
		runtime_.SetOption("rtx.atmosphere.sunElevation", angles.elevationDegrees);
		runtime_.SetOption("rtx.atmosphere.sunRotation", angles.rotationDegrees);
		log::debug("sun at {:.1f} up, {:.1f} around, hour {:.2f}", angles.elevationDegrees, angles.rotationDegrees, sky.currentGameHour);
		sun_ = angles;
	}

	void SkyBridge::ColorSun(Vec3 gameSunlight, float share)
	{
		const Vec3 tint = TintOf(gameSunlight);
		if (sunTint_ && !Differs(tint, *sunTint_) && std::fabs(share - sunTintShare_) < kSmallestTintStep)
			return;
		runtime_.SetGameValue("__sky.sunLight", std::format("{:.3f} {:.3f} {:.3f} {:.3f}", tint.x, tint.y, tint.z, share).c_str());
		log::debug("sunlight tint ({:.2f}, {:.2f}, {:.2f}), share {:.2f}", tint.x, tint.y, tint.z, share);
		sunTint_ = tint;
		sunTintShare_ = share;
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

		const Vec3 tint = TintOf(game::ToVec3(sky.sun->light->GetLightRuntimeData().diffuse));
		if (!moonTint_ || Differs(tint, *moonTint_)) {
			runtime_.SetOption("rtx.atmosphere.moon0.color", std::format("{:.3f}, {:.3f}, {:.3f}", tint.x, tint.y, tint.z).c_str());
			moonTint_ = tint;
		}
	}
}
