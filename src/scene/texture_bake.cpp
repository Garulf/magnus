#include "scene/texture_bake.h"

#include "log.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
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
			std::uint32_t darkIsClear;
			float         gain;
			float         opacityRow{ 1.0f };
			std::uint32_t bandsByOpacity{ 0 };
			std::uint32_t unused[2]{};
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

		ComPtr<ID3DBlob> Compile(const char* name, const char* source, const char* entry = "main", const char* target = "cs_5_0")
		{
			const auto module = LoadLibraryW(L"d3dcompiler_47.dll");
			const auto compile = module ? std::bit_cast<pD3DCompile>(GetProcAddress(module, "D3DCompile")) : nullptr;
			if (!compile) {
				log::error("d3dcompiler_47.dll did not load, flames, skin and metal keep the look of their plain textures");
				return nullptr;
			}
			ComPtr<ID3DBlob> code;
			ComPtr<ID3DBlob> messages;
			if (FAILED(compile(source, std::strlen(source), name, nullptr, nullptr, entry, target, 0, 0, &code, &messages))) {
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

		std::vector<TextureBaker::Texel> TexelsOf(ID3D11Texture2D& picture, UINT level)
		{
			ComPtr<ID3D11Device>        device;
			ComPtr<ID3D11DeviceContext> context;
			picture.GetDevice(&device);
			device->GetImmediateContext(&context);

			D3D11_TEXTURE2D_DESC description;
			picture.GetDesc(&description);
			description.Width = SizeAt(description.Width, level);
			description.Height = SizeAt(description.Height, level);
			description.MipLevels = 1;
			description.Usage = D3D11_USAGE_STAGING;
			description.BindFlags = 0;
			description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			TextureBaker::Picture    readable;
			D3D11_MAPPED_SUBRESOURCE mapped;
			if (FAILED(device->CreateTexture2D(&description, nullptr, &readable)))
				return {};
			context->CopySubresourceRegion(readable.Get(), 0, 0, 0, 0, &picture, level, nullptr);
			if (FAILED(context->Map(readable.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return {};

			const std::size_t                texelSize = description.Format == DXGI_FORMAT_R8_UNORM ? 1 : sizeof(TextureBaker::Texel);
			std::vector<TextureBaker::Texel> texels(static_cast<std::size_t>(description.Width) * description.Height);
			for (std::size_t i = 0; i < texels.size(); ++i) {
				const auto* row = static_cast<const std::byte*>(mapped.pData) + i / description.Width * mapped.RowPitch;
				std::memcpy(texels[i].data(), row + i % description.Width * texelSize, texelSize);
			}
			context->Unmap(readable.Get(), 0);
			return texels;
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
	uint  darkIsClear;
	float gain;
	float opacityRow;
	uint  bandsByOpacity;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const float4 grey = mask.Load(int3(id.x, id.y % bandHeight, level));
	const float  bandLine = (id.y / bandHeight + 0.5) / bands;
	const float  colorLine = bands > 1 && !bandsByOpacity ? bandLine : row;
	const float  opacityLine = bands > 1 && bandsByOpacity ? bandLine : opacityRow;
	const float3 color = saturate(gain * (lookUpColor ? palette.SampleLevel(smooth, float2(grey.g, colorLine), 0).rgb : grey.rgb));
	const float  opacity = lookUpOpacity ? palette.SampleLevel(smooth, float2(grey.a, opacityLine), 0).a : grey.a;
	target[id.xy] = float4(color, darkIsClear ? max(color.r, max(color.g, color.b)) : opacity);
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

	const char* const TextureBaker::kReliefSource = R"(
Texture2D<float4> directions : register(t0);
SamplerState      smooth : register(s0);

struct Corner
{
	float4 at : SV_Position;
	float3 place : PLACE;
	float3 normal : NORMAL;
	float2 texel : TEXCOORD;
};

Corner Unfold(float3 place : POSITION, float3 normal : NORMAL, float2 texel : TEXCOORD)
{
	Corner corner;
	corner.at = float4(texel.x * 2 - 1, 1 - texel.y * 2, 0.5, 1);
	corner.place = place;
	corner.normal = normal;
	corner.texel = texel;
	return corner;
}

float4 Paint(Corner corner) : SV_Target
{
	const float3 up = normalize(corner.normal);
	const float3 along = ddx(corner.place);
	const float3 flat = along - up * dot(up, along);
	const float  size = length(flat);
	if (!(size > 0))
		return float4(0.5, 0.5, 1, 1);
	const float3 right = flat / size;
	const float3 across = cross(up, right);
	const float3 down = dot(across, ddy(corner.place)) < 0 ? -across : across;
	const float3 wanted = normalize(directions.Sample(smooth, corner.texel).xzy * 2 - 1);
	return float4(float3(dot(wanted, right), dot(wanted, down), dot(wanted, up)) * 0.5 + 0.5, 1);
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

	bool TextureBaker::PrepareSampler(ID3D11Device& device)
	{
		if (!sampler_) {
			D3D11_SAMPLER_DESC smooth{};
			smooth.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
			smooth.AddressU = smooth.AddressV = smooth.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
			smooth.MaxLOD = D3D11_FLOAT32_MAX;
			device.CreateSamplerState(&smooth, &sampler_);
		}
		return sampler_ != nullptr;
	}

	bool TextureBaker::Prepare(ID3D11Device& device, Shader& shader)
	{
		if (!std::exchange(shader.attempted, true)) {
			if (const auto code = Compile(shader.name, shader.source))
				device.CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader.compiled);
		}
		return shader.compiled && PrepareSampler(device);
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
			return PaletteInput{ lookup.row, level, lookup.color, lookup.opacity, lookup.bands, SizeAt(picture->Height, level), lookup.darkIsClear, lookup.gain, lookup.opacityRow, lookup.bandsByOpacity };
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

	bool TextureBaker::PrepareRelief(ID3D11Device& device)
	{
		if (!std::exchange(reliefAttempted_, true)) {
			const auto unfold = Compile("relief", kReliefSource, "Unfold", "vs_5_0");
			const auto paint = Compile("relief", kReliefSource, "Paint", "ps_5_0");
			if (unfold && paint) {
				const D3D11_INPUT_ELEMENT_DESC corner[]{
					{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(SceneVertex, position), D3D11_INPUT_PER_VERTEX_DATA, 0 },
					{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(SceneVertex, normal), D3D11_INPUT_PER_VERTEX_DATA, 0 },
					{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(SceneVertex, texcoord), D3D11_INPUT_PER_VERTEX_DATA, 0 },
				};
				device.CreateVertexShader(unfold->GetBufferPointer(), unfold->GetBufferSize(), nullptr, &unfold_);
				device.CreatePixelShader(paint->GetBufferPointer(), paint->GetBufferSize(), nullptr, &relief_);
				device.CreateInputLayout(corner, static_cast<UINT>(std::size(corner)), unfold->GetBufferPointer(), unfold->GetBufferSize(), &corners_);
				const CD3D11_RASTERIZER_DESC bothSides(D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0.0f, 0.0f, TRUE, FALSE, FALSE, FALSE);
				device.CreateRasterizerState(&bothSides, &bothSides_);
			}
		}
		return unfold_ && relief_ && corners_ && bothSides_ && PrepareSampler(device);
	}

	TextureBaker::Body TextureBaker::Upload(ID3D11Device& device, std::span<const SceneVertex> vertices, std::span<const std::uint32_t> indices)
	{
		const auto upload = [&device](const void* data, std::size_t bytes, UINT use) {
			ComPtr<ID3D11Buffer>         buffer;
			const D3D11_BUFFER_DESC      layout{ static_cast<UINT>(bytes), D3D11_USAGE_IMMUTABLE, use, 0, 0, 0 };
			const D3D11_SUBRESOURCE_DATA content{ data, 0, 0 };
			device.CreateBuffer(&layout, &content, &buffer);
			return buffer;
		};
		return { upload(vertices.data(), vertices.size_bytes(), D3D11_BIND_VERTEX_BUFFER), upload(indices.data(), indices.size_bytes(), D3D11_BIND_INDEX_BUFFER),
			static_cast<UINT>(indices.size()) };
	}

	TextureBaker::Picture TextureBaker::BakeRelief(ID3D11ShaderResourceView& directions, const Body& body)
	{
		ComPtr<ID3D11Device> device;
		directions.GetDevice(&device);
		const auto source = DescribePicture(directions);
		if (!source || !body.vertices || !body.indices || !PrepareRelief(*device.Get()))
			return nullptr;

		const UINT                       first = FirstLevel(*source);
		const CD3D11_TEXTURE2D_DESC      description(DXGI_FORMAT_R8G8B8A8_UNORM, SizeAt(source->Width, first), SizeAt(source->Height, first), 1, 0,
			D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, 1, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS);
		Picture                          target;
		ComPtr<ID3D11RenderTargetView>   canvas;
		ComPtr<ID3D11ShaderResourceView> levels;
		ComPtr<ID3D11DeviceContext>      recorder;
		if (FAILED(device->CreateTexture2D(&description, nullptr, &target)) || FAILED(device->CreateRenderTargetView(target.Get(), nullptr, &canvas)) ||
			FAILED(device->CreateShaderResourceView(target.Get(), nullptr, &levels)) || FAILED(device->CreateDeferredContext(0, &recorder)))
			return nullptr;

		auto*           view = &directions;
		constexpr float kSmooth[]{ 0.5f, 0.5f, 1.0f, 1.0f };
		constexpr UINT  kStride = sizeof(SceneVertex);
		constexpr UINT  kStart = 0;
		recorder->ClearRenderTargetView(canvas.Get(), kSmooth);
		recorder->OMSetRenderTargets(1, canvas.GetAddressOf(), nullptr);
		recorder->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		recorder->IASetInputLayout(corners_.Get());
		recorder->IASetVertexBuffers(0, 1, body.vertices.GetAddressOf(), &kStride, &kStart);
		recorder->IASetIndexBuffer(body.indices.Get(), DXGI_FORMAT_R32_UINT, 0);
		recorder->VSSetShader(unfold_.Get(), nullptr, 0);
		recorder->PSSetShader(relief_.Get(), nullptr, 0);
		recorder->PSSetShaderResources(0, 1, &view);
		recorder->PSSetSamplers(0, 1, sampler_.GetAddressOf());
		recorder->RSSetState(bothSides_.Get());
		// Drawn around its place first, so that filtering at the seams finds skin and not the empty canvas.
		constexpr std::array<std::array<float, 2>, 9> kShifts{ { { -2, -2 }, { 2, -2 }, { -2, 2 }, { 2, 2 }, { -2, 0 }, { 2, 0 }, { 0, -2 }, { 0, 2 }, { 0, 0 } } };
		for (const auto& shift : kShifts) {
			const CD3D11_VIEWPORT viewport(shift[0], shift[1], static_cast<float>(description.Width), static_cast<float>(description.Height));
			recorder->RSSetViewports(1, &viewport);
			recorder->DrawIndexed(body.indexCount, 0, 0);
		}
		recorder->OMSetRenderTargets(0, nullptr, nullptr);
		recorder->GenerateMips(levels.Get());

		ComPtr<ID3D11CommandList>   recorded;
		ComPtr<ID3D11DeviceContext> context;
		if (FAILED(recorder->FinishCommandList(FALSE, &recorded)))
			return nullptr;
		device->GetImmediateContext(&context);
		// See Run. The game's own state comes back after the list.
		context->Flush();
		context->ExecuteCommandList(recorded.Get(), TRUE);
		return target;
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

	std::vector<TextureBaker::Texel> TextureBaker::Thumbnail(ID3D11ShaderResourceView& picture)
	{
		constexpr UINT kLongestSide = 64;
		const auto     description = DescribePicture(picture);
		if (!description)
			return {};
		UINT level = 0;
		while (level + 1 < description->MipLevels && SizeAt(std::max(description->Width, description->Height), level) > kLongestSide)
			++level;
		ComPtr<ID3D11Device> device;
		picture.GetDevice(&device);
		const Job  job{ palette_, { &picture, nullptr, nullptr }, SizeAt(description->Width, level), SizeAt(description->Height, level), 1 };
		const auto shrunk = Run(*device.Get(), job, [&](UINT) { return PaletteInput{ 1.0f, level, false, false, 1, job.height, false, 1.0f }; });
		return shrunk ? TexelsOf(*shrunk.Get(), 0) : std::vector<Texel>{};
	}

	TextureBaker::Texel TextureBaker::SmallestTexel(ID3D11Texture2D& picture)
	{
		D3D11_TEXTURE2D_DESC description;
		picture.GetDesc(&description);
		const auto texels = TexelsOf(picture, description.MipLevels - 1);
		return texels.empty() ? Texel{} : texels.front();
	}
}
