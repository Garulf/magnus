#pragma once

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
}
