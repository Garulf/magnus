#pragma once

#include "core/geometry.h"
#include "core/mesh_decode.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace magnus
{
	// Writes out pictures that the game mixes from several textures while it draws, for materials that take only one.
	class TextureBaker
	{
	public:
		using Picture = Microsoft::WRL::ComPtr<ID3D11Texture2D>;

		// How a grey mask is coloured through a palette. The runtime could look up the colours itself, but not the opacity.
		struct Lookup
		{
			// Which line of the palette gives the colours, from 0 to 1.
			float row{ 1.0f };
			// With 2 or more, that many copies on top of each other, coloured by lines spread over the palette instead.
			std::uint32_t bands{ 1 };
			bool  color{ false };
			bool  opacity{ false };
			// Leaves what is dark see-through instead, as if the picture were added to what lies behind it.
			bool  darkIsClear{ false };
			// Brightens the colours, as shown.
			float gain{ 1.0f };
			// Which line of the palette gives the opacity. The bands take lines of their own instead of this one where they
			// are for opacity, and then all have the colours of `row`.
			float opacityRow{ 1.0f };
			bool  bandsByOpacity{ false };
		};

		// The colour of a body, or the pictures of a face's make-up, scars and wrinkles. Missing pictures change nothing.
		struct SkinTone
		{
			Vec3                      tint{ 1.0f, 1.0f, 1.0f };
			ID3D11ShaderResourceView* paint{ nullptr };
			ID3D11ShaderResourceView* detail{ nullptr };
		};

		// A painted room that the game mirrors in metal, where one channel of a mask is white.
		struct PaintedRoom
		{
			ID3D11ShaderResourceView& room;
			ID3D11ShaderResourceView& mask;
			std::uint32_t             channel{ 0 };
			float                     strength{ 1.0f };
		};

		// One channel of a picture, stretched so that its black and white get these values. What leaves 0 to 1 is cut off.
		struct Ramp
		{
			std::uint32_t channel{ 0 };
			float         black{ 0.0f };
			float         white{ 1.0f };
			// Raises the greys between them when below 1.
			float exponent{ 1.0f };
		};

		// The triangles of a body, kept on the graphics card.
		struct Body
		{
			Microsoft::WRL::ComPtr<ID3D11Buffer> vertices;
			Microsoft::WRL::ComPtr<ID3D11Buffer> indices;
			UINT                                 indexCount{ 0 };
		};
		static Body Upload(ID3D11Device& device, std::span<const SceneVertex> vertices, std::span<const std::uint32_t> indices);

		// These give null when the graphics card refuses, and leave the game's own graphics state as it was.
		Picture BakePalette(ID3D11ShaderResourceView& mask, ID3D11ShaderResourceView& palette, const Lookup& lookup);
		Picture BakeSkin(ID3D11ShaderResourceView& skin, const SkinTone& tone);
		// Adds the average of the room to the colour, as light and shade act on both alike in the game.
		Picture BakeMirror(ID3D11ShaderResourceView& metal, const PaintedRoom& painted);
		// The game's pictures of skin hold directions in the space of the whole body. The runtime wants them beside the
		// smooth surface, so the body is unfolded over its picture.
		Picture BakeRelief(ID3D11ShaderResourceView& directions, const Body& body);
		// The one texel or few that a whole picture shrinks to: waits for the graphics card.
		using Texel = std::array<std::uint8_t, 4>;
		Texel SmallestTexel(ID3D11Texture2D& picture);
		// The picture made small, about as a tree far away shows it. Empty when the graphics card refuses.
		std::vector<Texel> Thumbnail(ID3D11ShaderResourceView& picture);

		Picture BakeValues(ID3D11ShaderResourceView& picture, const Ramp& ramp);

	private:
		struct Shader
		{
			const char*                                 name;
			const char*                                 source;
			Microsoft::WRL::ComPtr<ID3D11ComputeShader> compiled{};
			bool                                        attempted{ false };
		};

		// What a shader reads and how large the picture is that it writes.
		struct Job
		{
			Shader&                                  shader;
			std::array<ID3D11ShaderResourceView*, 3> views;
			UINT                                     width;
			UINT                                     height;
			UINT                                     levels;
			DXGI_FORMAT                              format{ DXGI_FORMAT_R8G8B8A8_UNORM };
		};

		// Asks for the shader's input at each level of the picture.
		template <class InputOfLevel>
		Picture Run(ID3D11Device& device, const Job& job, InputOfLevel&& inputOf);
		bool    Prepare(ID3D11Device& device, Shader& shader);
		bool    PrepareSampler(ID3D11Device& device);
		bool    PrepareRelief(ID3D11Device& device);

		static const char* const kPaletteSource;
		static const char* const kSkinSource;
		static const char* const kMirrorSource;
		static const char* const kReliefSource;
		static const char* const kValuesSource;

		Shader                                     palette_{ "palette", kPaletteSource };
		Shader                                     skin_{ "skin", kSkinSource };
		Shader                                     mirror_{ "mirror", kMirrorSource };
		Shader                                     values_{ "values", kValuesSource };
		Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;

		Microsoft::WRL::ComPtr<ID3D11VertexShader>    unfold_;
		Microsoft::WRL::ComPtr<ID3D11PixelShader>     relief_;
		Microsoft::WRL::ComPtr<ID3D11InputLayout>     corners_;
		Microsoft::WRL::ComPtr<ID3D11RasterizerState> bothSides_;
		bool                                          reliefAttempted_{ false };
	};
}
