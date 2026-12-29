#pragma once

#include "core/geometry.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	inline constexpr float kDisplayGamma = 2.2f;

	inline float ToDisplay(float linear)
	{
		return std::pow(std::max(linear, 0.0f), 1.0f / kDisplayGamma);
	}

	// Skyrim lights in display space, the path tracer in linear light.
	inline Vec3 ToLinear(Vec3 display)
	{
		const auto      channel = [](float value) { return std::pow(std::max(value, 0.0f), kDisplayGamma); };
		return { channel(display.x), channel(display.y), channel(display.z) };
	}
}
