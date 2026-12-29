#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>

namespace magnus
{
	// Effect textures are often grey masks that the game colours through a palette. This writes out the coloured picture,
	// since the runtime can look up colours in a palette but not opacity.
	class PaletteBaker
	{
	public:
		struct Lookup
		{
			// Which line of the palette gives the colours, from 0 to 1.
			float row{ 1.0f };
			// With 2 or more, that many copies on top of each other, coloured by lines spread over the palette instead.
			std::uint32_t bands{ 1 };
			bool  color{ false };
			bool  opacity{ false };
		};

		// Null when the graphics card refuses. Leaves the game's own graphics state as it was.
		Microsoft::WRL::ComPtr<ID3D11Texture2D> Bake(ID3D11ShaderResourceView& mask, ID3D11ShaderResourceView& palette, const Lookup& lookup);

	private:
		bool Prepare(ID3D11Device& device);

		Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader_;
		Microsoft::WRL::ComPtr<ID3D11SamplerState>  sampler_;
		bool                                        attempted_{ false };
	};
}
