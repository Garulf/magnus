#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace magnus
{
	// The whole buffer, read back from the graphics card, which waits for it. Empty when it cannot be read.
	std::vector<std::uint16_t> DownloadShorts(ID3D11Buffer& source);

	// Ground tiles share an index buffer of which the game keeps no copy in memory. This reads it back from the
	// graphics card, once per buffer. Use it on the render thread only.
	class IndexReadback
	{
	public:
		// Empty when the buffer holds fewer indices or cannot be read.
		std::span<const std::uint16_t> Read(ID3D11Buffer* buffer, std::size_t count);

	private:
		struct Copy
		{
			// Keeps the address from standing for another buffer.
			Microsoft::WRL::ComPtr<ID3D11Buffer> source;
			std::vector<std::uint16_t>           indices;
		};

		std::unordered_map<ID3D11Buffer*, Copy> copies_;
	};
}
