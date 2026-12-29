#pragma once

#include <d3d11.h>

#include <string>

namespace magnus::tools
{
	struct Rgb
	{
		unsigned r, g, b;
	};

	bool Readable(DXGI_FORMAT format);
	Rgb  Decode(DXGI_FORMAT format, const unsigned char* pixel);

	// Writes a BMP and returns the mean brightness from 0 to 255, or a negative number if it could not.
	// An empty path only measures.
	float SavePicture(ID3D11Texture2D* source, const std::string& path);
}
