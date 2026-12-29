#pragma once

#include "core/geometry.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	// Skyrim lights in display space, the path tracer in linear light.
	inline Vec3 ToLinear(Vec3 display)
	{
		constexpr float kDisplayGamma = 2.2f;
		const auto      channel = [](float value) { return std::pow(std::max(value, 0.0f), kDisplayGamma); };
		return { channel(display.x), channel(display.y), channel(display.z) };
	}
}
