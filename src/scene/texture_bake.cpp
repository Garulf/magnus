#include "scene/texture_bake.h"

#include "log.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

namespace magnus
{
	namespace
	{
		using Microsoft::WRL::ComPtr;

		constexpr UINT kGroupSize = 8;

		struct PaletteInput
		{
			float         row;
			std::uint32_t level;
			std::uint32_t lookUpColor;
			std::uint32_t lookUpOpacity;
			std::uint32_t bands;
			std::uint32_t bandHeight;
			std::uint32_t unused[2];
		};
		static_assert(sizeof(PaletteInput) % 16 == 0);

		struct SkinInput
		{
			Vec3          tint;
			std::uint32_t level;
			std::uint32_t painted;
			std::uint32_t detailed;
			std::uint32_t width;
			std::uint32_t height;
		};
		static_assert(sizeof(SkinInput) % 16 == 0);

		struct MirrorInput
		{
			std::uint32_t level;
			std::uint32_t channel;
			std::uint32_t width;
			std::uint32_t height;
			float         strength;
			float         padding[3]{};
		};
		static_assert(sizeof(MirrorInput) % 16 == 0);

		struct ValuesInput
		{
			std::uint32_t level;
			std::uint32_t channel;
			float         black;
			float         white;
			float         exponent;
			float         padding[3]{};
		};
		static_assert(sizeof(ValuesInput) % 16 == 0);

		ComPtr<ID3DBlob> Compile(const char* name, const char* source)
		{
			const auto module = LoadLibraryW(L"d3dcompiler_47.dll");
			const auto compile = module ? std::bit_cast<pD3DCompile>(GetProcAddress(module, "D3DCompile")) : nullptr;
			if (!compile) {
				log::error("d3dcompiler_47.dll did not load, flames, skin and metal keep the look of their plain textures");
				return nullptr;
			}
			ComPtr<ID3DBlob> code;
			ComPtr<ID3DBlob> messages;
			if (FAILED(compile(source, std::strlen(source), name, nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, &messages))) {
				log::error("the {} shader did not compile: {}", name, messages ? static_cast<const char*>(messages->GetBufferPointer()) : "");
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
				for (UINT slot = 0; slot < views_.size(); ++slot)
					context_.CSGetShaderResources(slot, 1, &views_[slot]);
				context_.CSGetSamplers(0, 1, &sampler_);
				context_.CSGetConstantBuffers(0, 1, &constants_);
				context_.CSGetUnorderedAccessViews(0, 1, &target_);
			}
			~ComputeState()
			{
				const UINT keepCounter = ~0u;
				context_.CSSetUnorderedAccessViews(0, 1, target_.GetAddressOf(), &keepCounter);
				for (UINT slot = 0; slot < views_.size(); ++slot)
					context_.CSSetShaderResources(slot, 1, views_[slot].GetAddressOf());
				context_.CSSetSamplers(0, 1, sampler_.GetAddressOf());
				context_.CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
				context_.CSSetShader(shader_.Get(), nullptr, 0);
			}
			ComputeState(const ComputeState&) = delete;
			ComputeState& operator=(const ComputeState&) = delete;

		private:
			ID3D11DeviceContext&                            context_;
			ComPtr<ID3D11ComputeShader>                     shader_;
			std::array<ComPtr<ID3D11ShaderResourceView>, 3> views_;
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

		// Pictures written here are not compressed and there are many, so they are kept small enough for a whole village.
		UINT FirstLevel(const D3D11_TEXTURE2D_DESC& picture)
		{
			constexpr UINT kLargest = 1024;
			UINT           level = 0;
			while (level + 1 < picture.MipLevels && SizeAt(std::max(picture.Width, picture.Height), level) > kLargest)
				++level;
			return level;
		}

		std::optional<D3D11_TEXTURE2D_DESC> DescribePicture(ID3D11ShaderResourceView& view)
		{
			ComPtr<ID3D11Resource>  resource;
			ComPtr<ID3D11Texture2D> picture;
			view.GetResource(&resource);
			if (FAILED(resource.As(&picture)))
				return std::nullopt;
			D3D11_TEXTURE2D_DESC description;
			picture->GetDesc(&description);
			return description;
		}

		UINT GroupsFor(UINT size)
		{
			return (size + kGroupSize - 1) / kGroupSize;
		}
	}

	const char* const TextureBaker::kPaletteSource = R"(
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

	const char* const TextureBaker::kSkinSource = R"(
Texture2D<float4>         skin : register(t0);
Texture2D<float4>         paint : register(t1);
Texture2D<float4>         detail : register(t2);
SamplerState              smooth : register(s0);
RWTexture2D<unorm float4> target : register(u0);

cbuffer Tone : register(b0)
{
	float3 tint;
	uint   level;
	uint   painted;
	uint   detailed;
	uint2  size;
};

static const float  kDetailStrength = 255.0 / 64.0;
static const float3 kDetailLift = float3(1, 0, 1) / 255.0;
static const float3 kPlainDetail = 0.25;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	// Proton's compiler reads the skin at decimal addresses if id.xy itself is turned into decimals here.
	const uint2  halfTexels = 2 * id.xy + 1;
	const float2 at = (float2)halfTexels / (2 * size);
	const float4 base = skin.Load(int3(id.xy, level));
	const float3 tone = painted ? paint.SampleLevel(smooth, at, 0).rgb : tint;
	const float3 marks = detailed ? detail.SampleLevel(smooth, at, 0).rgb : kPlainDetail;
	const float3 toned = base.rgb * base.rgb + 2 * tone * base.rgb * (1 - base.rgb);
	target[id.xy] = float4(saturate(toned * kDetailStrength * (marks + kDetailLift)), base.a);
}
)";

	const char* const TextureBaker::kMirrorSource = R"(
Texture2D<float4>         metal : register(t0);
Texture2D<float4>         mask : register(t1);
TextureCube<float4>       room : register(t2);
SamplerState              smooth : register(s0);
RWTexture2D<unorm float4> target : register(u0);

cbuffer Mirror : register(b0)
{
	uint  level;
	uint  channel;
	uint2 size;
	float strength;
};

static const float kSmallestLevel = 15;

float3 Wall(float3 towards)
{
	return room.SampleLevel(smooth, towards, kSmallestLevel).rgb;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const uint2  halfTexels = 2 * id.xy + 1;
	const float2 at = (float2)halfTexels / (2 * size);
	const float4 base = metal.Load(int3(id.xy, level));
	const float4 masks = mask.SampleLevel(smooth, at, 0);
	const float3 walls = Wall(float3(1, 0, 0)) + Wall(float3(-1, 0, 0)) + Wall(float3(0, 1, 0)) + Wall(float3(0, -1, 0)) + Wall(float3(0, 0, 1)) + Wall(float3(0, 0, -1));
	target[id.xy] = float4(saturate(base.rgb + walls / 6 * strength * (channel == 3 ? masks.a : masks.r)), base.a);
}
)";

	const char* const TextureBaker::kValuesSource = R"(
Texture2D<float4>        picture : register(t0);
RWTexture2D<unorm float> target : register(u0);

cbuffer Ramp : register(b0)
{
	uint  level;
	uint  channel;
	float black;
	float white;
	float exponent;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const float4 texel = picture.Load(int3(id.xy, level));
	target[id.xy] = lerp(black, white, pow(saturate(channel == 3 ? texel.a : texel.r), exponent));
}
)";

	bool TextureBaker::Prepare(ID3D11Device& device, Shader& shader)
	{
		if (!sampler_) {
			D3D11_SAMPLER_DESC smooth{};
			smooth.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
			smooth.AddressU = smooth.AddressV = smooth.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
			smooth.MaxLOD = D3D11_FLOAT32_MAX;
			device.CreateSamplerState(&smooth, &sampler_);
		}
		if (!std::exchange(shader.attempted, true)) {
			if (const auto code = Compile(shader.name, shader.source))
				device.CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader.compiled);
		}
		return shader.compiled && sampler_;
	}

	template <class InputOfLevel>
	TextureBaker::Picture TextureBaker::Run(ID3D11Device& device, const Job& job, InputOfLevel&& inputOf)
	{
		if (!Prepare(device, job.shader))
			return nullptr;

		D3D11_TEXTURE2D_DESC description{};
		description.Width = job.width;
		description.Height = job.height;
		description.MipLevels = job.levels;
		description.ArraySize = 1;
		description.Format = job.format;
		description.SampleDesc.Count = 1;
		description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
		Picture target;
		if (FAILED(device.CreateTexture2D(&description, nullptr, &target)))
			return nullptr;

		struct Level
		{
			ComPtr<ID3D11Buffer>              constants;
			ComPtr<ID3D11UnorderedAccessView> output;
		};
		std::vector<Level> levels(job.levels);
		for (UINT level = 0; level < job.levels; ++level) {
			const auto                   input = inputOf(level);
			const D3D11_BUFFER_DESC      inputLayout{ sizeof(input), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
			const D3D11_SUBRESOURCE_DATA inputData{ &input, 0, 0 };
			const CD3D11_UNORDERED_ACCESS_VIEW_DESC levelOnly(D3D11_UAV_DIMENSION_TEXTURE2D, job.format, level);
			if (FAILED(device.CreateBuffer(&inputLayout, &inputData, &levels[level].constants)) ||
				FAILED(device.CreateUnorderedAccessView(target.Get(), &levelOnly, &levels[level].output)))
				return nullptr;
		}

		ComPtr<ID3D11DeviceContext> context;
		device.GetImmediateContext(&context);
		// The runtime fills new textures and buffers in a command list of its own. Unless that is sent first, the shader
		// works with ones that are still to be filled.
		context->Flush();
		const ComputeState restoreAfterwards(*context.Get());
		context->CSSetShader(job.shader.compiled.Get(), nullptr, 0);
		context->CSSetShaderResources(0, static_cast<UINT>(job.views.size()), job.views.data());
		context->CSSetSamplers(0, 1, sampler_.GetAddressOf());
		for (UINT level = 0; level < job.levels; ++level) {
			context->CSSetConstantBuffers(0, 1, levels[level].constants.GetAddressOf());
			context->CSSetUnorderedAccessViews(0, 1, levels[level].output.GetAddressOf(), nullptr);
			context->Dispatch(GroupsFor(SizeAt(job.width, level)), GroupsFor(SizeAt(job.height, level)), 1);
		}
		return target;
	}

	TextureBaker::Picture TextureBaker::BakePalette(ID3D11ShaderResourceView& mask, ID3D11ShaderResourceView& palette, const Lookup& lookup)
	{
		ComPtr<ID3D11Device> device;
		mask.GetDevice(&device);
		const auto picture = DescribePicture(mask);
		if (!picture)
			return nullptr;
		const Job job{ palette_, { &mask, &palette, nullptr }, picture->Width, picture->Height * lookup.bands, LevelsFor(*picture, lookup.bands) };
		return Run(*device.Get(), job, [&](UINT level) {
			return PaletteInput{ lookup.row, level, lookup.color, lookup.opacity, lookup.bands, SizeAt(picture->Height, level), {} };
		});
	}

	TextureBaker::Picture TextureBaker::BakeSkin(ID3D11ShaderResourceView& skin, const SkinTone& tone)
	{
		ComPtr<ID3D11Device> device;
		skin.GetDevice(&device);
		const auto picture = DescribePicture(skin);
		if (!picture)
			return nullptr;
		const UINT first = FirstLevel(*picture);
		log::debug("skin of {} x {}, {} levels, format {}, tint ({:.2f}, {:.2f}, {:.2f})", picture->Width, picture->Height, picture->MipLevels,
			static_cast<int>(picture->Format), tone.tint.x, tone.tint.y, tone.tint.z);
		const Job  job{ skin_, { &skin, tone.paint, tone.detail }, SizeAt(picture->Width, first), SizeAt(picture->Height, first), picture->MipLevels - first };
		return Run(*device.Get(), job, [&](UINT level) {
			return SkinInput{ tone.tint, first + level, tone.paint != nullptr, tone.detail != nullptr, SizeAt(job.width, level), SizeAt(job.height, level) };
		});
	}

	TextureBaker::Picture TextureBaker::BakeMirror(ID3D11ShaderResourceView& metal, const PaintedRoom& painted)
	{
		D3D11_SHADER_RESOURCE_VIEW_DESC room;
		painted.room.GetDesc(&room);
		const auto picture = DescribePicture(metal);
		if (!picture || room.ViewDimension != D3D11_SRV_DIMENSION_TEXTURECUBE)
			return nullptr;
		ComPtr<ID3D11Device> device;
		metal.GetDevice(&device);
		const UINT first = FirstLevel(*picture);
		const Job  job{ mirror_, { &metal, &painted.mask, &painted.room }, SizeAt(picture->Width, first), SizeAt(picture->Height, first), picture->MipLevels - first };
		return Run(*device.Get(), job, [&](UINT level) {
			return MirrorInput{ first + level, painted.channel, SizeAt(job.width, level), SizeAt(job.height, level), painted.strength };
		});
	}

	TextureBaker::Picture TextureBaker::BakeValues(ID3D11ShaderResourceView& picture, const Ramp& ramp)
	{
		ComPtr<ID3D11Device> device;
		picture.GetDevice(&device);
		const auto source = DescribePicture(picture);
		if (!source)
			return nullptr;
		const UINT first = FirstLevel(*source);
		const Job  job{ values_, { &picture, nullptr, nullptr }, SizeAt(source->Width, first), SizeAt(source->Height, first), source->MipLevels - first,
			DXGI_FORMAT_R8_UNORM };
		return Run(*device.Get(), job, [&](UINT level) {
			return ValuesInput{ first + level, ramp.channel, ramp.black, ramp.white, ramp.exponent };
		});
	}

	TextureBaker::Texel TextureBaker::SmallestTexel(ID3D11Texture2D& picture)
	{
		ComPtr<ID3D11Device>        device;
		ComPtr<ID3D11DeviceContext> context;
		picture.GetDevice(&device);
		device->GetImmediateContext(&context);

		D3D11_TEXTURE2D_DESC description;
		picture.GetDesc(&description);
		const UINT smallest = description.MipLevels - 1;
		description.Width = SizeAt(description.Width, smallest);
		description.Height = SizeAt(description.Height, smallest);
		description.MipLevels = 1;
		description.Usage = D3D11_USAGE_STAGING;
		description.BindFlags = 0;
		description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		Texel                    texel{};
		Picture                  readable;
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(device->CreateTexture2D(&description, nullptr, &readable)))
			return texel;
		context->CopySubresourceRegion(readable.Get(), 0, 0, 0, 0, &picture, smallest, nullptr);
		if (FAILED(context->Map(readable.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			return texel;
		std::memcpy(texel.data(), mapped.pData, description.Format == DXGI_FORMAT_R8_UNORM ? 1 : texel.size());
		context->Unmap(readable.Get(), 0);
		return texel;
	}
}
