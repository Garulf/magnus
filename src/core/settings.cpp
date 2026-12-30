#include "core/settings.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <functional>
#include <map>
#include <string>

namespace magnus
{
	namespace
	{
		std::string_view Trim(std::string_view text)
		{
			const auto first = text.find_first_not_of(" \t\r\n");
			if (first == std::string_view::npos)
				return {};
			return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
		}

		std::string Lower(std::string_view text)
		{
			std::string out(text);
			std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return out;
		}

		using Setter = std::function<void(std::string_view)>;

		Setter Bind(bool& target)
		{
			return [&target](std::string_view value) {
				const auto word = Lower(value);
				if (word == "1" || word == "true" || word == "yes" || word == "on")
					target = true;
				else if (word == "0" || word == "false" || word == "no" || word == "off")
					target = false;
			};
		}

		template <class Number>
		Setter Bind(Number& target, Number low, Number high)
		{
			return [&target, low, high](std::string_view value) {
				Number parsed{};
				const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), parsed);
				if (error != std::errc{} || end != value.data() + value.size())
					return;
				if (std::isfinite(static_cast<double>(parsed)))
					target = std::clamp(parsed, low, high);
			};
		}
	}

	Settings ParseSettings(std::string_view text)
	{
		Settings                            settings;
		const std::map<std::string, Setter> setters{
			{ "general.enabled", Bind(settings.enabled) },
			{ "general.verboselog", Bind(settings.verboseLog) },
			{ "general.skipgameworld", Bind(settings.skipGameWorld) },
			{ "ambient.zerorasterambient", Bind(settings.zeroRasterAmbient) },
			{ "scene.skinned", Bind(settings.skinned) },
			{ "scene.terrain", Bind(settings.terrain) },
			{ "scene.water", Bind(settings.water) },
			{ "scene.riverflow", Bind(settings.riverFlow, 0.0f, 5.0f) },
			{ "scene.grass", Bind(settings.grass) },
			{ "scene.grasswind", Bind(settings.grassWind, 0.0f, 10.0f) },
			{ "scene.treewind", Bind(settings.treeWind, 0.0f, 10.0f) },
			{ "scene.hands", Bind(settings.hands) },
			{ "scene.effects", Bind(settings.effects) },
			{ "scene.particles", Bind(settings.particles) },
			{ "scene.distantlod", Bind(settings.distantLod) },
			{ "scene.distantshadows", Bind(settings.distantShadows) },
			{ "scene.meshbudgetms", Bind(settings.meshBudgetMs, 0.5f, 1000.0f) },
			{ "materials.vertexcolors", Bind(settings.vertexColors) },
			{ "materials.roughness", Bind(settings.roughness, 0.0f, 1.0f) },
			{ "materials.gloss", Bind(settings.gloss) },
			{ "materials.metal", Bind(settings.metal, 0.0f, 4.0f) },
			{ "materials.relief", Bind(settings.relief) },
			{ "materials.glow", Bind(settings.glow, 0.0f, 100.0f) },
			{ "materials.windowglow", Bind(settings.windowGlow, 0.0f, 100.0f) },
			{ "materials.leaflight", Bind(settings.leafLight, 0.0f, 3.0f) },
			{ "materials.maxtexturesize", Bind(settings.maxTextureSize, 0, 16384) },
			{ "lights.enabled", Bind(settings.lights) },
			{ "lights.intensity", Bind(settings.lightIntensity, 0.0f, 1000.0f) },
			{ "lights.gainbyday", Bind(settings.lightGainByDay, 0.0f, 1000.0f) },
			{ "sky.sunrotationoffset", Bind(settings.sunRotationOffset, -360.0f, 360.0f) },
			{ "sky.closedinteriorsdark", Bind(settings.closedInteriorsDark) },
			{ "sky.fog", Bind(settings.fog) },
			{ "picture.grade", Bind(settings.grade) },
			{ "picture.interiorexposure", Bind(settings.interiorExposure, -8.0f, 8.0f) },
			{ "picture.dayexposure", Bind(settings.dayExposure, -8.0f, 8.0f) },
			{ "picture.nightexposure", Bind(settings.nightExposure, -8.0f, 8.0f) },
			{ "picture.steadyexposure", Bind(settings.steadyExposure) },
		};

		std::string section;
		while (!text.empty()) {
			const auto newline = text.find('\n');
			auto       line = text.substr(0, newline);
			text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);

			line = Trim(line.substr(0, line.find_first_of(";#")));
			if (line.size() > 1 && line.front() == '[' && line.back() == ']') {
				section = Lower(Trim(line.substr(1, line.size() - 2)));
				continue;
			}
			const auto equals = line.find('=');
			if (equals == std::string_view::npos)
				continue;
			const auto setter = setters.find(section + "." + Lower(Trim(line.substr(0, equals))));
			if (setter != setters.end())
				setter->second(Trim(line.substr(equals + 1)));
		}
		return settings;
	}
}
