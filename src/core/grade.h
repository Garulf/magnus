#pragma once

#include "core/geometry.h"

namespace magnus
{
	// What a place does to the colours of the whole picture. A tint pulls every colour towards its own brightness times the tint.
	struct Grade
	{
		float saturation{ 1.0f };
		float brightness{ 1.0f };
		float contrast{ 1.0f };
		Vec3  tint{ 1.0f, 1.0f, 1.0f };
		float tintAmount{ 0.0f };
	};

	// The game grades display values and tints last. The runtime grades linear light and tints before it saturates.
	// The result makes the runtime colour a grey surface as the game would.
	Grade ForLinearLight(const Grade& game);
}
