#pragma once

#include <cstddef>
#include <vector>

namespace magnus::tools
{
	struct Rgb
	{
		unsigned r, g, b;
	};

	// ffmpeg's yuv420p in BT.709 with limited range. Width and height must be even.
	std::vector<char> ToPlanar(const std::vector<Rgb>& pixels, std::size_t width, std::size_t height);
}
