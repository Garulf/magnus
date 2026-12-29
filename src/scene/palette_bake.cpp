#include "scene/palette_bake.h"

#include "log.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace magnus
{
	namespace
	{
		using Microsoft::WRL::ComPtr;

		constexpr UINT kGroupSize = 8;

		constexpr char kSource[] = R"(
Texture2D<float4>         mask : register(t0);
Texture2D<float4>         palette : register(t1);
SamplerState              smooth : register(s0);
RWTexture2D<unorm float4> target : register(u0);

cbuffer Lookup : register(b0)
{
	float row;
	uint  level;
	uint  lookUpColor;
	uint  lookUpOpacity;
	uint  bands;
	uint  bandHeight;
	uint2 unused;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const float4 grey = mask.Load(int3(id.x, id.y % bandHeight, level));
	const float  paletteLine = bands > 1 ? (id.y / bandHeight + 0.5) / bands : row;
	const float3 color = lookUpColor ? palette.SampleLevel(smooth, float2(grey.g, paletteLine), 0).rgb : grey.rgb;
	const float  opacity = lookUpOpacity ? palette.SampleLevel(smooth, float2(grey.a, 1), 0).a : grey.a;
	target[id.xy] = float4(color, opacity);
}
)";

		struct ShaderInput
		{
			float         row;
			std::uint32_t level;
			std::uint32_t lookUpColor;
			std::uint32_t lookUpOpacity;
			std::uint32_t bands;
			std::uint32_t bandHeight;
			std::uint32_t unused[2];
		};
		static_assert(sizeof(ShaderInput) % 16 == 0);

		ComPtr<ID3DBlob> Compile()
		{
			const auto module = LoadLibraryW(L"d3dcompiler_47.dll");
			const auto compile = module ? std::bit_cast<pD3DCompile>(GetProcAddress(module, "D3DCompile")) : nullptr;
			if (!compile) {
				log::error("d3dcompiler_47.dll did not load, flames stay grey");
				return nullptr;
			}
			ComPtr<ID3DBlob> code;
			ComPtr<ID3DBlob> messages;
			if (FAILED(compile(kSource, std::strlen(kSource), "palette_bake", nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, &messages))) {
				log::error("the palette shader did not compile: {}", messages ? static_cast<const char*>(messages->GetBufferPointer()) : "");
				return nullptr;
			}
			return code;
		}

		// Puts back what the game had bound for compute shaders.
		class ComputeState
		{
		public:
			explicit ComputeState(ID3D11DeviceContext& context) :
				context_(context)
			{
				context_.CSGetShader(&shader_, nullptr, nullptr);
				context_.CSGetShaderResources(0, 1, &views_[0]);
				context_.CSGetShaderResources(1, 1, &views_[1]);
				context_.CSGetSamplers(0, 1, &sampler_);
				context_.CSGetConstantBuffers(0, 1, &constants_);
				context_.CSGetUnorderedAccessViews(0, 1, &target_);
			}
			~ComputeState()
			{
				const UINT keepCounter = ~0u;
				context_.CSSetUnorderedAccessViews(0, 1, target_.GetAddressOf(), &keepCounter);
				ID3D11ShaderResourceView* const views[]{ views_[0].Get(), views_[1].Get() };
				context_.CSSetShaderResources(0, 2, views);
				context_.CSSetSamplers(0, 1, sampler_.GetAddressOf());
				context_.CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
				context_.CSSetShader(shader_.Get(), nullptr, 0);
			}
			ComputeState(const ComputeState&) = delete;
			ComputeState& operator=(const ComputeState&) = delete;

		private:
			ID3D11DeviceContext&                            context_;
			ComPtr<ID3D11ComputeShader>                     shader_;
			std::array<ComPtr<ID3D11ShaderResourceView>, 2> views_;
			ComPtr<ID3D11SamplerState>                      sampler_;
			ComPtr<ID3D11Buffer>                            constants_;
			ComPtr<ID3D11UnorderedAccessView>               target_;
		};

		UINT SizeAt(UINT size, UINT level)
		{
			return std::max(size >> level, 1u);
		}

		// Smaller levels would squeeze several bands into one line of texels.
		UINT LevelsFor(const D3D11_TEXTURE2D_DESC& mask, std::uint32_t bands)
		{
			return bands > 1 ? std::min(mask.MipLevels, static_cast<UINT>(std::bit_width(mask.Height))) : mask.MipLevels;
		}

		ComPtr<ID3D11Texture2D> CreateTarget(ID3D11Device& device, const D3D11_TEXTURE2D_DESC& mask, std::uint32_t bands)
		{
			D3D11_TEXTURE2D_DESC description{};
			description.Width = mask.Width;
			description.Height = mask.Height * bands;
			description.MipLevels = LevelsFor(mask, bands);
			description.ArraySize = 1;
			description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			description.SampleDesc.Count = 1;
			description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;

			ComPtr<ID3D11Texture2D> target;
			device.CreateTexture2D(&description, nullptr, &target);
			return target;
		}

		UINT GroupsFor(UINT size)
		{
			return (size + kGroupSize - 1) / kGroupSize;
		}
	}

	bool PaletteBaker::Prepare(ID3D11Device& device)
	{
		if (attempted_)
			return shader_ && sampler_;
		attempted_ = true;

		D3D11_SAMPLER_DESC smooth{};
		smooth.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
		smooth.AddressU = smooth.AddressV = smooth.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		smooth.MaxLOD = D3D11_FLOAT32_MAX;
		device.CreateSamplerState(&smooth, &sampler_);
		if (const auto code = Compile())
			device.CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader_);
		return shader_ && sampler_;
	}

	ComPtr<ID3D11Texture2D> PaletteBaker::Bake(ID3D11ShaderResourceView& mask, ID3D11ShaderResourceView& palette, const Lookup& lookup)
	{
		ComPtr<ID3D11Device>        device;
		ComPtr<ID3D11DeviceContext> context;
		ComPtr<ID3D11Resource>      resource;
		ComPtr<ID3D11Texture2D>     picture;
		mask.GetDevice(&device);
		device->GetImmediateContext(&context);
		mask.GetResource(&resource);
		if (FAILED(resource.As(&picture)) || !Prepare(*device.Get()))
			return nullptr;

		D3D11_TEXTURE2D_DESC description;
		picture->GetDesc(&description);
		const auto target = CreateTarget(*device.Get(), description, lookup.bands);
		if (!target)
			return nullptr;

		const ComputeState              restoreAfterwards(*context.Get());
		ID3D11ShaderResourceView* const views[]{ &mask, &palette };
		context->CSSetShader(shader_.Get(), nullptr, 0);
		context->CSSetShaderResources(0, 2, views);
		context->CSSetSamplers(0, 1, sampler_.GetAddressOf());
		for (UINT level = 0; level < LevelsFor(description, lookup.bands); ++level) {
			const UINT                   bandHeight = SizeAt(description.Height, level);
			const ShaderInput            input{ lookup.row, level, lookup.color, lookup.opacity, lookup.bands, bandHeight, {} };
			const D3D11_BUFFER_DESC      inputLayout{ sizeof(input), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
			const D3D11_SUBRESOURCE_DATA inputData{ &input, 0, 0 };
			const CD3D11_UNORDERED_ACCESS_VIEW_DESC levelOnly(D3D11_UAV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R8G8B8A8_UNORM, level);
			ComPtr<ID3D11Buffer>              constants;
			ComPtr<ID3D11UnorderedAccessView> output;
			if (FAILED(device->CreateBuffer(&inputLayout, &inputData, &constants)) ||
				FAILED(device->CreateUnorderedAccessView(target.Get(), &levelOnly, &output)))
				return nullptr;
			context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
			context->CSSetUnorderedAccessViews(0, 1, output.GetAddressOf(), nullptr);
			context->Dispatch(GroupsFor(SizeAt(description.Width, level)), GroupsFor(bandHeight * lookup.bands), 1);
		}
		return target;
	}
}
