#pragma once

#include <string_view>

namespace magnus
{
	struct Settings
	{
		bool  enabled{ true };
		bool  verboseLog{ false };
		bool  zeroRasterAmbient{ true };
		bool  skipGameWorld{ true };

		bool  skinned{ true };
		bool  terrain{ true };
		bool  water{ true };
		float riverFlow{ 1.0f };
		bool  grass{ true };
		float grassWind{ 1.0f };
		float treeWind{ 1.0f };
		bool  hands{ true };
		bool  effects{ true };
		bool  particles{ true };
		bool  distantLod{ true };
		bool  distantShadows{ false };
		float meshBudgetMs{ 4.0f };

		bool  vertexColors{ true };
		float roughness{ 0.8f };
		bool  gloss{ true };
		float metal{ 1.0f };
		bool  relief{ true };
		float glow{ 0.125f };
		float windowGlow{ 0.002f };
		float leafLight{ 1.0f };
		int   maxTextureSize{ 2048 };

		bool  lights{ true };
		float lightIntensity{ 1.0f };
		float lightGainByDay{ 30.0f };

		float sunRotationOffset{ 0.0f };
		bool  closedInteriorsDark{ true };
		bool  fog{ true };

		float interiorExposure{ -1.9f };
		float dayExposure{ -0.35f };
		float nightExposure{ 1.9f };
		bool  steadyExposure{ true };
		bool  grade{ true };
	};

	// Reads "key = value" lines under [sections]. Unknown keys and unreadable values keep their defaults.
	Settings ParseSettings(std::string_view text);
}
