#include "scene/sky.h"

#include "core/fog.h"
#include "log.h"
#include "scene/game.h"

#include <RE/B/BSVolumetricLightingRenderData.h>
#include <RE/C/Clouds.h>
#include <RE/I/ImageSpaceManager.h>
#include <RE/M/Misc.h>
#include <RE/M/Moon.h>
#include <RE/N/NiDirectionalLight.h>
#include <RE/S/Setting.h>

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

		// This far below the horizon the sun leaves the sky dark, but the runtime still shines it on drifting snow.
		constexpr float       kSunIsGone = -18.0f;
		constexpr const char* kNoSun = "sunIlluminance*=0, 0, 0;";

		constexpr const char* kClearWeather = "Clear";
		// A clear day of the game has a few thin streaks where the runtime's own has heaps of white.
		constexpr const char* kThinClouds = "cloudCoverageMean=0.12;cloudDensity*=0.5;";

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
				return kClearWeather;
			const auto& flags = weather->data.flags;
			if (flags.any(Flag::kRainy))
				return "Storm";
			if (flags.any(Flag::kSnow, Flag::kCloudy))
				return "Overcast";
			return kClearWeather;
		}

		std::string ColorText(Vec3 color)
		{
			return std::format("{:.2f}, {:.2f}, {:.2f}", color.x, color.y, color.z);
		}

		// The game's own setting for its volumetric light. A game without one shows it.
		bool ShowsSunbeams()
		{
			const auto* setting = RE::GetINISetting("bVolumetricLightingEnable:Display");
			return !setting || setting->GetBool();
		}

		Vec3 LightOfSun(const RE::Sky& sky)
		{
			return sky.sun && sky.sun->light ? game::ToVec3(sky.sun->light->GetLightRuntimeData().diffuse) : Vec3{};
		}

		// The game lights shade from six sides. The older single colour of a weather can be of quite another hue.
		Vec3 LightOfShade(const RE::Sky& sky)
		{
			Vec3 sum;
			for (const auto& axis : sky.directionalAmbientColors) {
				for (const auto& side : axis)
					sum = sum + game::ToVec3(side);
			}
			return sum * (1.0f / 6.0f);
		}

		// How much stronger than its weather's colour the game's sun shines on everything but grass.
		float GainOfSun(const RE::NiDirectionalLight& sun)
		{
			auto*       manager = RE::ImageSpaceManager::GetSingleton();
			const float gain = sun.GetLightRuntimeData().fade * (manager ? manager->GetImageSpaceData().baseData.hdr.sunlightScale : 1.0f);
			return std::isfinite(gain) && gain > 0.0f ? gain : 1.0f;
		}

		Vec3 ShareOfGrassUnder(const RE::Sky& sky)
		{
			const auto* sun = sky.sun ? sky.sun->light.get() : nullptr;
			if (!sun)
				return { 1.0f, 1.0f, 1.0f };
			const auto& light = sun->GetLightRuntimeData();
			return GrassShare({
				.sun = game::ToVec3(light.diffuse),
				.shadeOnGrass = game::ToVec3(light.ambient),
				.shadeElsewhere = LightOfShade(sky),
				.sunGainElsewhere = GainOfSun(*sun),
				.sunHeight = -sun->GetDirectionalLightRuntimeData().worldDir.z,
			});
		}

		// The farthest land fades into the sky, past where the game's sunbeams end.
		Vec3 FarHaze(const RE::Sky& sky, Vec3 sunbeams)
		{
			constexpr float kSunbeamsFar = 0.5f;
			return game::ToVec3(sky.skyColor[RE::TESWeather::ColorTypes::kFogFar]) + sunbeams * kSunbeamsFar;
		}

		Vec3 SunbeamsOf(const RE::Sky& sky)
		{
			if (!ShowsSunbeams())
				return {};
			const auto& beams = RE::BSVolumetricLightingRenderData::GetCurrentRenderData();
			const float own = std::clamp(beams.customColor.contribution, 0.0f, 1.0f);
			return SunbeamsIn(LightOfSun(sky) * (1.0f - own) + game::ToVec3(beams.color) * own, beams.intensity);
		}

		// The game draws its clouds in layers, each with a colour and a strength. Only the hue counts. White if it shows none.
		Vec3 ColorOfClouds(const RE::Sky& sky)
		{
			Vec3 sum;
			for (std::uint16_t i = 0; sky.clouds && i < std::min<std::uint16_t>(sky.clouds->numLayers, RE::Clouds::kTotalLayers); ++i) {
				const float alpha = std::clamp(sky.clouds->alphas[i], 0.0f, 1.0f);
				sum = sum + game::ToVec3(sky.clouds->colors[i]) * alpha;
			}
			const float brightest = std::max({ sum.x, sum.y, sum.z });
			return std::isfinite(brightest) && brightest > 0.0f ? sum * (1.0f / brightest) : Vec3{ 1, 1, 1 };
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
		daylight_ = 0.0f;
		shareOfGrass_ = { 1.0f, 1.0f, 1.0f };
		auto* sky = RE::Sky::GetSingleton();
		if (sky && (!interior || showsSky)) {
			MoveSun(*sky);
			MoveMoon(*sky);
			ShowWeather(*sky);
			if (!interior) {
				const float night = NightShare(ReadDayTimes(*sky));
				const Vec3  sunbeams = SunbeamsOf(*sky);
				daylight_ = 1.0f - night;
				shareOfGrass_ = ShareOfGrassUnder(*sky);
				ShowFog(*sky, sunbeams);
				PaintSky(*sky, sunbeams, night);
				Expose(std::lerp(settings_.dayExposure, settings_.nightExposure, night));
				// Clouds dim the runtime's light by another amount than the game's, so under them the picture decides.
				const bool sunshine = sun_ && settings_.steadyExposure && weather_ == kClearWeather;
				LimitExposure(sunshine ? ExposureUnder(sun_->elevationDegrees, daylight_) : ExposureRange{});
				const float sunInShade = sun_ && settings_.distantShadows ? SunInShade(sun_->elevationDegrees) * daylight_ : 0.0f;
				ColorShade(TintOf(LightOfShade(*sky) + LightOfSun(*sky) * sunInShade), 1.0f);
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
			LimitExposure({});
			ColorShade({ 1, 1, 1 }, 0.0f);
			HideFog();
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

	void SkyBridge::LimitExposure(ExposureRange range)
	{
		auto text = std::format("{:.2f} {:.2f}", range.low, range.high);
		if (exposureRange_ == text)
			return;
		runtime_.SetGameValue("__sky.exposureRange", text.c_str());
		log::debug("exposure from {}", text);
		exposureRange_ = std::move(text);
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

	void SkyBridge::ShowOption(const std::string& key, std::string value)
	{
		auto& shown = shownOptions_[key];
		if (shown == value)
			return;
		runtime_.SetOption(key.c_str(), value.c_str());
		log::debug("{} = {}", key, value);
		shown = std::move(value);
	}

	void SkyBridge::HideFog()
	{
		ShowOption("rtx.skyProvider.glowFogMax", "0");
	}

	void SkyBridge::ShowFog(const RE::Sky& sky, Vec3 sunbeams)
	{
		using Color = RE::TESWeather::ColorTypes;
		const auto fog = settings_.fog ? MatchFog({ sky.fogNear, sky.fogFar, sky.fogPower, sky.fogClamp }) : std::nullopt;
		// The presets' own haze would add to the game's fog, and dense air would keep the sun from the ground.
		const bool sunIsGone = sun_ && sun_->elevationDegrees < kSunIsGone;
		AdjustSky(std::string(fog ? "fogVisibilityMeters=0;aerosolDensity=base;" : "") + (sunIsGone ? kNoSun : "") + (weather_ == kClearWeather ? kThinClouds : ""));
		if (!fog) {
			HideFog();
			return;
		}
		// Measured in the game's picture at noon, in the morning and at night.
		constexpr float   kSunbeamsNear = 1.25f;
		const auto        glow = SplitGlow({ FarHaze(sky, sunbeams), game::ToVec3(sky.skyColor[Color::kFogNear]) + sunbeams * kSunbeamsNear });
		const std::string prefix = "rtx.skyProvider.glowFog";
		ShowOption(prefix + "Color", ColorText(glow.colors[0]));
		ShowOption(prefix + "NearColor", ColorText(glow.colors[1]));
		ShowOption(prefix + "StartMeters", std::format("{:.0f}", fog->start));
		ShowOption(prefix + "EndMeters", std::format("{:.0f}", fog->end));
		ShowOption(prefix + "Power", std::format("{:.2f}", fog->power));
		ShowOption(prefix + "DisplayLevel", std::format("{:.2f}", glow.level * kHazeGain));
		ShowOption(prefix + "CutAtMax", "True");
		ShowOption(prefix + "DisplayBlend", "True");
		ShowOption(prefix + "Max", std::format("{:.2f}", fog->max));
	}

	void SkyBridge::PaintSky(const RE::Sky& sky, Vec3 sunbeams, float night)
	{
		using Color = RE::TESWeather::ColorTypes;
		// The game's sunbeams light up the air before the land. The sky behind it stays as it is painted.
		const Vec3        horizon = game::ToVec3(sky.skyColor[Color::kHorizon]);
		const Vec3        middle = game::ToVec3(sky.skyColor[Color::kSkyLower]);
		const auto        paint = SplitGlow({ game::ToVec3(sky.skyColor[Color::kSkyUpper]), middle, horizon, FarHaze(sky, sunbeams) });
		const std::string prefix = "rtx.skyProvider.palette";
		ShowOption(prefix + "Zenith", ColorText(paint.colors[0]));
		ShowOption(prefix + "Middle", ColorText(paint.colors[1]));
		ShowOption(prefix + "Horizon", ColorText(paint.colors[2]));
		ShowOption(prefix + "Haze", ColorText(paint.colors[3]));
		ShowOption(prefix + "Clouds", ColorText(ColorOfClouds(sky)));
		ShowOption(prefix + "Amount", "1");
		const Vec3 brightest{ std::max(horizon.x, middle.x), std::max(horizon.y, middle.y), std::max(horizon.z, middle.z) };
		// The limit counts only where the sky is brighter, which the runtime's own hardly is.
		const float gain = std::lerp(8.0f, 2.0f, night);
		ShowOption("rtx.skyProvider.displayGain", ColorText({ gain, gain, gain }));
		ShowOption("rtx.skyProvider.displayLimit", std::format("{:.2f}", SkyLimit(brightest)));
		// Or the brighter sky would whiten near things too. At night it would dim the glow of lamps.
		ShowOption("rtx.skyProvider.displayLimitThinHaze", std::format("{:.1f}", 1.0f - night));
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
		towardsSun_ = DirectionToSun(sun, times);
		const auto angles = SkyAnglesFrom(*towardsSun_, settings_.sunRotationOffset);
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
