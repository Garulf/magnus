#pragma once

#include "core/geometry.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace magnus
{
	struct GameLight
	{
		Vec3  color{};
		float fade{ 1.0f };
		float radius{ 0.0f };
	};

	struct SphereEmitter
	{
		float radius{ 0.0f };
		Vec3  radiance{};
	};

	// A small sphere whose inverse-square light equals the game's falloff halfway to the light's radius.
	// Nothing for lights that add no light, including the negative ones the game uses to darken places.
	std::optional<SphereEmitter> MatchSphere(const GameLight& light, float intensity);

	struct SkyAngles
	{
		float elevationDegrees{ 0.0f };
		float rotationDegrees{ 0.0f };
	};

	SkyAngles SkyAnglesFrom(Vec3 direction, float rotationOffsetDegrees);

	struct DayTimes
	{
		float hour{ 12.0f };
		float sunrise{ 7.0f };
		float sunset{ 19.0f };
	};

	// Directions to the disc the game draws and to where its light comes from. The light stands higher than the disc, so
	// that a low sun still shines over the mountains.
	struct GameSun
	{
		Vec3 disc{};
		Vec3 light{};
	};

	// How far the sun follows the game's light and not its disc: 0 at sunrise, sunset and night, 1 from a quarter of an hour into the day.
	float SunlightShare(const DayTimes& times);

	// 0 while the sun is up, 1 from an hour after sunset to an hour before sunrise.
	float NightShare(const DayTimes& times);

	// By day the place of the game's sun. At night the game parks its sun near the horizon, so the path
	// goes on below the ground from west to east instead.
	Vec3 DirectionToSun(const GameSun& sun, const DayTimes& times);

	// How much stronger lamps shine in a share of daylight, from the gain they have in full daylight.
	float LampGain(float gainByDay, float daylight);

	// The hue a lamp's light has together with the room's own light, which the path tracer leaves out, as bright as the lamp alone.
	Vec3 LitWith(Vec3 lamp, Vec3 ambient);

	// How much of the shade under a low sun the game lights as if the sun shone there, since no mountain casts a shadow in it.
	float SunInShade(float sunElevationDegrees);

	// The game's light on a meadow. Its grass takes the sun as the weather gives it, everything else takes it stronger.
	struct MeadowLight
	{
		Vec3  sun{};
		Vec3  shadeOnGrass{};
		Vec3  shadeElsewhere{};
		float sunGainElsewhere{ 1.0f };
		// The sine of the sun's elevation.
		float sunHeight{ 0.0f };
	};

	// How bright the game shows grass beside ground of the same colour, from 0 to 1 for red, green and blue.
	Vec3 GrassShare(const MeadowLight& light);

	// The stops between which the picture may choose its exposure. The runtime's own limits by default.
	struct ExposureRange
	{
		float low{ -16.0f };
		float high{ 16.0f };
	};

	// The game shows sunshine equally bright wherever the eye turns. A low sun leaves the picture more and more freedom.
	ExposureRange ExposureUnder(float sunElevationDegrees, float daylight);

	// How brightly the game shows a leaf that is lit from behind, beside one lit from the front. Its soft light reaches
	// around a leaf by the roll-off of its material.
	float LightThroughLeaves(float rollOff);

	// The average colour of the needles and leaves in a picture, without what lies between them. Black when there are none.
	Vec3 MeanOfSolid(std::span<const std::array<std::uint8_t, 4>> texels);

	// Whether a tree carries snow, by the average colour of its branches. Needles and leaves are greener than snow, and bare
	// twigs are browner.
	bool IsSnowy(Vec3 meanColor);

	// How much brighter the game shows a picture of snowy branches, as it adds the picture to the light that falls on it.
	float GainOfSnow(Vec3 meanColor);

	// Whether something this far away keeps the sun off the land. The game draws shadows up to a limit only. Something that
	// moves back and forth across it does not flicker.
	bool ShadesTheSun(float distance, float limit, bool didBefore);

	// The tint of a light at even brightness, so that it colours another light without dimming it.
	Vec3 TintOf(Vec3 gameLight);

	float VerticalFovDegrees(float frustumTop, float frustumBottom);

	// The game sets the width of both views, for the world and for the player's hands. This is the height of the second,
	// zoomed as much as the first.
	float HandsFovDegrees(float worldVerticalFov, float worldSetting, float handsSetting);
}
