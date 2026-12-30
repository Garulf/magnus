#include "planar.h"

namespace magnus::tools
{
	namespace
	{
		// Fixed point with 16 bits after the point.
		constexpr int kHalf = 1 << 15;

		char Luma(const Rgb& pixel)
		{
			return static_cast<char>(16 + ((11966 * static_cast<int>(pixel.r) + 40254 * static_cast<int>(pixel.g) + 4064 * static_cast<int>(pixel.b) + kHalf) >> 16));
		}

		struct Chroma
		{
			char blue, red;
		};

		// Of the sum of four pixels.
		Chroma ChromaOf(int r, int g, int b)
		{
			constexpr int kRound = kHalf * 4;
			return {
				static_cast<char>(128 + ((-6596 * r - 22189 * g + 28785 * b + kRound) >> 18)),
				static_cast<char>(128 + ((28785 * r - 26145 * g - 2640 * b + kRound) >> 18))
			};
		}
	}

	std::vector<char> ToPlanar(const std::vector<Rgb>& pixels, std::size_t width, std::size_t height)
	{
		const std::size_t area = width * height;
		std::vector<char> planar(area + area / 2);
		for (std::size_t i = 0; i < area; ++i)
			planar[i] = Luma(pixels[i]);
		auto* blue = planar.data() + area;
		auto* red = blue + area / 4;
		for (std::size_t y = 0; y < height; y += 2) {
			for (std::size_t x = 0; x < width; x += 2) {
				const Rgb* top = &pixels[y * width + x];
				const Rgb* bottom = top + width;
				const auto sum = [&](unsigned Rgb::*part) { return static_cast<int>(top[0].*part + top[1].*part + bottom[0].*part + bottom[1].*part); };
				const auto chroma = ChromaOf(sum(&Rgb::r), sum(&Rgb::g), sum(&Rgb::b));
				*blue++ = chroma.blue;
				*red++ = chroma.red;
			}
		}
		return planar;
	}
}
