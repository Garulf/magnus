#pragma once

#include <d3d11.h>

#include <string>

namespace magnus::tools
{
	// Writes a BMP and returns the mean brightness from 0 to 255, or a negative number if it could not.
	// An empty path only measures.
	float SavePicture(ID3D11Texture2D* source, const std::string& path);
}
