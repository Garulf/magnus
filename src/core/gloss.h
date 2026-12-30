#pragma once

#include "core/geometry.h"

namespace magnus
{
	// The roughness of a surface where the game's gloss mask is black, and where it is white.
	struct GlossRange
	{
		float dull{ 1.0f };
		float shiny{ 1.0f };

		bool Varies() const { return shiny < dull; }
	};

	// Follows the game's specular power, a Blinn-Phong exponent. Nothing gets duller than the plain roughness.
	GlossRange GlossFrom(float specularPower, float plainRoughness);

	struct GameHighlight
	{
		float power{ 1.0f };
		float strength{ 1.0f };
		Vec3  color{ 1.0f, 1.0f, 1.0f };
	};

	struct Highlight
	{
		float roughness{ 1.0f };
		// What a white spot of the gloss mask mirrors head on. The game adds its highlights to the light that a surface
		// scatters, so they get far brighter than those of real stone or wood.
		Vec3 reflectivity{};
	};

	// A highlight that adds as much light to a bumpy surface as the game's.
	Highlight HighlightFrom(const GameHighlight& game, float plainRoughness);
}
