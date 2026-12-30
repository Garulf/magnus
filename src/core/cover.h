#pragma once

namespace magnus
{
	// How the game lays moss or snow on what faces up, as its shapes store it.
	struct GameCover
	{
		float falloffScale{ 0.0f };
		float falloffBias{ 0.0f };
		float noiseTiling{ 0.0f };
		float leastFacing{ 0.0f };
	};

	// The cover lies where facing up - threshold - noiseAmount * noise is above zero.
	struct CoverRule
	{
		float threshold{ 1.0f };
		float noiseAmount{ 0.0f };
		float tilesPerUnit{ 0.0f };
	};

	// How often a picture with its own tiles per unit repeats for each time that the noise does.
	float PictureTiling(float picturesPerUnit, float noisePerUnit);

	// Out of reach for any slope when the game's numbers make no sense.
	CoverRule CoverRuleFrom(const GameCover& game);
}
