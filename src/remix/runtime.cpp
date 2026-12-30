#include "remix/runtime.h"

#include "core/color.h"
#include "core/hash.h"
#include "log.h"
#include "remix/texture_format.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>
#include <iterator>
#include <utility>

namespace magnus
{
	static_assert(sizeof(SceneVertex) == sizeof(remixapi_HardcodedVertex));
	static_assert(offsetof(SceneVertex, normal) == offsetof(remixapi_HardcodedVertex, normal));
	static_assert(offsetof(SceneVertex, texcoord) == offsetof(remixapi_HardcodedVertex, texcoord));
	static_assert(offsetof(SceneVertex, color) == offsetof(remixapi_HardcodedVertex, color));
	static_assert(sizeof(Affine) == sizeof(remixapi_Transform));
	static_assert(sizeof(ParticleVertex) == sizeof(remixapi_ParticleVertex));

	namespace
	{
		constexpr remixapi_Float3D kUntextured{ 0.5f, 0.5f, 0.5f };

		// Texture widths per second: small waves with the wind and a wide swell across them, which never line up.
		constexpr float kWaveDrift[2]{ 0.0290f, 0.0217f };
		constexpr float kSwellDrift[2]{ -0.0097f, 0.0161f };
		constexpr float kSwellScale = 0.31f;
		// On rivers the game mixes copies of one size only, a swell would draw wide patches of glints between them. Slightly
		// different sizes and paces keep the two layers from looking like one sliding picture.
		constexpr float kRiverLayerScale = 1.13f;
		constexpr float kRiverLayerPace = 0.86f;
		constexpr float kWaterRefraction = 1.33f;
		// The runtime's documented size of the struct's third revision.
		constexpr std::uint32_t kWavesBodySize = sizeof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT) -
		                                         offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, bodySize);
		constexpr std::uint32_t kReflectivityBodySize = 24;
		constexpr std::uint32_t kCrevicesBodySize = 24;
		static_assert(kWavesBodySize == 72);

		constexpr float kVerticalFovMin = 1.0f;
		constexpr float kVerticalFovMax = 170.0f;

		constexpr std::uint8_t kWrapClamp = 0;
		constexpr std::uint8_t kWrapRepeat = 1;
		constexpr std::uint8_t kFilterLinear = 1;

		// Texture stage arguments and operations, in the runtime's own numbering.
		constexpr std::uint32_t kArgumentNone = 0;
		constexpr std::uint32_t kArgumentTexture = 1;
		constexpr std::uint32_t kArgumentVertexColor = 2;
		constexpr std::uint32_t kArgumentFactor = 3;
		constexpr std::uint32_t kSourceAlpha = 6;
		constexpr std::uint32_t kOneMinusSourceAlpha = 7;
		constexpr std::uint32_t kSelectFirstArgument = 1;
		constexpr std::uint32_t kModulate = 3;
		constexpr std::uint32_t kWriteAllChannels = 0xF;

		remixapi_Float3D ToFloat3D(Vec3 v)
		{
			return { v.x, v.y, v.z };
		}

		remixapi_Transform ToTransform(const Affine& affine)
		{
			return std::bit_cast<remixapi_Transform>(affine);
		}

		bool Succeeded(remixapi_ErrorCode code)
		{
			return code == REMIXAPI_ERROR_CODE_SUCCESS;
		}

		template <class Function>
		bool Resolve(HMODULE module, const char* name, Function& function)
		{
			function = reinterpret_cast<Function>(GetProcAddress(module, name));
			if (!function)
				log::error("the Remix runtime has no {}", name);
			return function != nullptr;
		}

		std::uint32_t OpaqueColor(Vec3 color)
		{
			const auto level = [](float share) { return static_cast<std::uint32_t>(std::lround(std::clamp(share, 0.0f, 1.0f) * 255.0f)); };
			return 0xFF000000u | (level(color.x) << 16) | (level(color.y) << 8) | level(color.z);
		}

		remixapi_InstanceInfoBlendEXT DescribeBlend(const InstanceLook& look)
		{
			remixapi_InstanceInfoBlendEXT blend{};
			blend.sType = REMIXAPI_STRUCT_TYPE_INSTANCE_INFO_BLEND_EXT;
			blend.alphaTestEnabled = look.alpha.test;
			blend.alphaTestReferenceValue = look.alpha.threshold;
			blend.alphaTestCompareOp = look.alpha.compare;
			blend.alphaBlendEnabled = look.alpha.blend;
			blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = look.alpha.source;
			blend.dstColorBlendFactor = blend.dstAlphaBlendFactor = look.alpha.destination;
			blend.textureColorArg1Source = kArgumentTexture;
			blend.textureColorArg2Source = look.vertexColors ? kArgumentVertexColor : kArgumentNone;
			blend.textureColorOperation = kModulate;
			blend.textureAlphaArg1Source = kArgumentTexture;
			blend.textureAlphaArg2Source = look.vertexAlpha ? kArgumentVertexColor : kArgumentNone;
			blend.textureAlphaOperation = look.vertexAlpha ? kModulate : kSelectFirstArgument;
			blend.tFactor = OpaqueColor(look.tint);
			blend.isTextureFactorBlend = std::min({ look.tint.x, look.tint.y, look.tint.z }) < 1.0f;
			blend.writeMask = kWriteAllChannels;
			if (look.passesSunlight && !look.alpha.blend) {
				blend.alphaBlendEnabled = true;
				blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = kSourceAlpha;
				blend.dstColorBlendFactor = blend.dstAlphaBlendFactor = kOneMinusSourceAlpha;
				if (!look.alpha.test) {
					blend.textureAlphaArg1Source = kArgumentFactor;
					blend.textureAlphaOperation = kSelectFirstArgument;
				}
			}
			return blend;
		}

		remixapi_InstanceInfoGpuInstancingEXT DescribeCopies(std::span<const Affine> copies)
		{
			remixapi_InstanceInfoGpuInstancingEXT many{};
			many.sType = REMIXAPI_STRUCT_TYPE_INSTANCE_INFO_GPU_INSTANCING_EXT;
			many.instanceTransforms_values = reinterpret_cast<const remixapi_Transform*>(copies.data());
			many.instanceTransforms_count = static_cast<std::uint32_t>(copies.size());
			return many;
		}

		remixapi_InstanceInfoWindEXT WindOf(std::uint32_t model, std::uint32_t revision)
		{
			remixapi_InstanceInfoWindEXT wind{};
			wind.sType = REMIXAPI_STRUCT_TYPE_INSTANCE_INFO_WIND_EXT;
			wind.bodySize = static_cast<std::uint32_t>(sizeof(wind) - offsetof(remixapi_InstanceInfoWindEXT, bodySize));
			wind.revision = revision;
			wind.model = model;
			wind.amplitude = 1.0f;
			return wind;
		}

		// Fallout 4's trees also bend. Without a height they only flutter, as Skyrim's do.
		remixapi_InstanceInfoWindEXT DescribeWind(const LeafFlutter& flutter)
		{
			constexpr std::uint32_t kRevision = 1;
			auto                    wind = WindOf(REMIXAPI_WIND_MODEL_FO4_TREE, kRevision);
			wind.amplitude = flutter.width > 0.0f ? 1.0f : 0.0f;
			wind.leafPhase = flutter.phase;
			wind.ampMin = wind.ampHalf = flutter.width / 2.0f;
			wind.leafScale = 1.0f;
			wind.direction[0] = 1.0f;
			return wind;
		}

		// The runtime knows Fallout 4's wave, which is Skyrim's plus 1 at a pace that its weather sets.
		remixapi_InstanceInfoWindEXT DescribeWind(const GrassLean& lean)
		{
			constexpr float         kPace = 0.4f;
			constexpr float         kWaveLength = 128.0f;
			constexpr Vec3          kNorth{ 0, 1, 0 };
			constexpr std::uint32_t kRevision = 2;

			const Vec3 direction = ToTraced(kNorth);
			auto       wind = WindOf(REMIXAPI_WIND_MODEL_FO4_GRASS, kRevision);
			wind.ampMin = -lean.strength;
			wind.ampHalf = lean.strength;
			wind.direction[0] = direction.x;
			wind.direction[1] = direction.y;
			wind.direction[2] = direction.z;
			wind.time = lean.time;
			wind.timePrev = lean.previousTime;
			wind.speed = kPace;
			wind.weight[0] = lean.bend.atGround;
			wind.weight[3] = lean.bend.perHeight;
			wind.phaseOffset = lean.waveStart / kWaveLength;
			wind.gameScale = 1.0f;
			return wind;
		}

		remixapi_InstanceInfo DescribeInstance(const Mesh& mesh, const Affine& transform, const InstanceLook& look, void* next)
		{
			remixapi_InstanceInfo info{};
			info.sType = REMIXAPI_STRUCT_TYPE_INSTANCE_INFO;
			info.pNext = next;
			info.categoryFlags = look.categories;
			info.mesh = mesh.Handle();
			info.transform = ToTransform(transform);
			info.doubleSided = look.doubleSided;
			return info;
		}

		remixapi_MaterialInfoCoverEXT DescribeSettled(const SettledCover& settled)
		{
			const auto hashOf = [](const TextureRef& texture) { return texture ? texture->Hash() : 0; };

			remixapi_MaterialInfoCoverEXT info{};
			info.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_COVER_EXT;
			info.bodySize = sizeof(info) - offsetof(remixapi_MaterialInfoCoverEXT, bodySize);
			info.revision = 1;
			info.flags = settled.heldOffByAlpha ? REMIXAPI_MATERIAL_COVER_FLAG_VERTEX_ALPHA : 0;
			info.roughness = settled.roughness;
			info.albedo.texture = hashOf(settled.albedo);
			info.normal.texture = hashOf(settled.normal);
			info.noise.texture = hashOf(settled.noise);
			info.tint[0] = settled.tint.x;
			info.tint[1] = settled.tint.y;
			info.tint[2] = settled.tint.z;
			info.threshold = settled.rule.threshold;
			info.up[2] = 1.0f;
			info.noiseAmount = settled.rule.noiseAmount;
			info.axisU[0] = info.axisV[1] = settled.rule.tilesPerUnit;
			info.edge = settled.edge;
			info.textureScale = settled.pictureTiling;
			info.vertexAlphaShift = settled.thickenedByAlpha;
			return info;
		}

		remixapi_MaterialInfoLayersEXT DescribeCoverings(std::span<const Covering> coverings)
		{
			remixapi_MaterialInfoLayersEXT info{};
			info.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_LAYERS_EXT;
			info.bodySize = sizeof(info) - offsetof(remixapi_MaterialInfoLayersEXT, bodySize);
			info.revision = 1;
			info.flags = REMIXAPI_MATERIAL_LAYERS_FLAG_WEIGHTED_SUM;
			info.layerCount = static_cast<std::uint32_t>(std::min(coverings.size(), std::size(info.layers)));
			for (std::uint32_t i = 0; i < info.layerCount; ++i) {
				auto& layer = info.layers[i];
				layer.albedo.texture = coverings[i].albedo ? coverings[i].albedo->Hash() : 0;
				layer.normal.texture = coverings[i].normal ? coverings[i].normal->Hash() : 0;
				layer.maskSource = REMIXAPI_LAYER_MASK_VERTEX_WEIGHT;
				layer.maskChannel = i;
			}
			return info;
		}

		struct SphereLight
		{
			SphereLight(std::uint64_t hash, Vec3 position, const SphereEmitter& emitter)
			{
				sphere.sType = REMIXAPI_STRUCT_TYPE_LIGHT_INFO_SPHERE_EXT;
				sphere.position = ToFloat3D(position);
				sphere.radius = emitter.radius;
				sphere.volumetricRadianceScale = 1.0f;
				info.sType = REMIXAPI_STRUCT_TYPE_LIGHT_INFO;
				info.pNext = &sphere;
				info.hash = hash;
				info.radiance = ToFloat3D(emitter.radiance);
				// The runtime puts other lights to sleep once they were updated a number of times.
				info.isDynamic = true;
			}
			SphereLight(const SphereLight&) = delete;
			SphereLight& operator=(const SphereLight&) = delete;

			remixapi_LightInfoSphereEXT sphere{};
			remixapi_LightInfo          info{};
		};
	}

	Texture::Texture(Runtime& runtime, remixapi_TextureHandle handle, std::uint64_t hash, Microsoft::WRL::ComPtr<ID3D11Texture2D> source,
		Microsoft::WRL::ComPtr<ID3D11Texture2D> imported) :
		runtime_(runtime), handle_(handle), hash_(hash), path_(std::format(L"0x{:016X}", hash)), source_(std::move(source)), imported_(std::move(imported))
	{}

	Texture::~Texture()
	{
		runtime_.api_.DestroyTexture(handle_);
	}

	std::uint64_t MaterialDescription::Hash() const
	{
		std::uint64_t hash = kHashSeed;
		for (const auto* texture : { &albedo, &normal, &emissive, &roughnessMap, &metalMap })
			hash = MixHash(hash, *texture ? (*texture)->Hash() : 0);
		hash = MixHash(hash, std::bit_cast<std::uint32_t>(emissiveIntensity));
		hash = MixHash(hash, std::bit_cast<std::uint32_t>(roughness));
		hash = HashBytes(&reflectivity, sizeof(reflectivity), hash);
		hash = MixHash(hash, std::bit_cast<std::uint32_t>(litShare));
		hash = MixHash(hash, std::bit_cast<std::uint32_t>(leafLight));
		hash = MixHash(hash, std::bit_cast<std::uint32_t>(openness));
		if (water)
			hash = HashBytes(&*water, sizeof(*water), hash);
		for (const auto& covering : coverings) {
			hash = MixHash(hash, covering.albedo ? covering.albedo->Hash() : 0);
			hash = MixHash(hash, covering.normal ? covering.normal->Hash() : 0);
		}
		if (settled) {
			for (const auto* texture : { &settled->albedo, &settled->normal, &settled->noise })
				hash = MixHash(hash, *texture ? (*texture)->Hash() : 0);
			hash = HashBytes(&settled->tint, sizeof(settled->tint), hash);
			hash = HashBytes(&settled->rule, sizeof(settled->rule), hash);
			for (const float value : { settled->pictureTiling, settled->roughness, settled->thickenedByAlpha, settled->edge })
				hash = MixHash(hash, std::bit_cast<std::uint32_t>(value));
			hash = MixHash(hash, settled->heldOffByAlpha);
		}
		return MixHash(hash, (clampU ? 1u : 0u) | (clampV ? 2u : 0u) | (glossInNormalAlpha ? 4u : 0u));
	}

	Material::Material(Runtime& runtime, remixapi_MaterialHandle handle, MaterialDescription description) :
		runtime_(runtime), handle_(handle), description_(std::move(description))
	{}

	Material::~Material()
	{
		runtime_.api_.DestroyMaterial(handle_);
	}

	Mesh::Mesh(Runtime& runtime, remixapi_MeshHandle handle, std::vector<MaterialRef> materials) :
		runtime_(runtime), handle_(handle), materials_(std::move(materials))
	{}

	Mesh::~Mesh()
	{
		runtime_.api_.DestroyMesh(handle_);
	}

	bool Runtime::Exports::Resolve(HMODULE module)
	{
		return magnus::Resolve(module, "remixapi_RegisterD3D11Device", registerDevice) &&
		       magnus::Resolve(module, "remixapi_RenderD3D11", render) &&
		       magnus::Resolve(module, "remixapi_PrepareD3D11TextureEx", prepareTexture) &&
		       magnus::Resolve(module, "remixapi_ImportD3D11TextureEx", importTexture) &&
		       magnus::Resolve(module, "remixapi_ReplaceD3D11TextureEx", replaceTexture) &&
		       magnus::Resolve(module, "remixapi_ReleaseD3D11Texture", releaseTexture) &&
		       magnus::Resolve(module, "remixapi_CreateRetainedInstance", createRetained) &&
		       magnus::Resolve(module, "remixapi_UpdateRetainedInstance", describeRetained) &&
		       magnus::Resolve(module, "remixapi_UpdateRetainedInstances", updateRetained) &&
		       magnus::Resolve(module, "remixapi_DestroyRetainedInstances", destroyRetained) &&
		       magnus::Resolve(module, "remixapi_DrawRetainedInstances", drawRetained);
	}

	std::unique_ptr<Runtime> Runtime::Attach(ID3D11Device* device)
	{
		remixapi_Interface api{};
		HMODULE            module = nullptr;
		std::uint64_t      version = 0;
		const auto         status = remixapi_lib_loadRemixDllAndInitializeMinVersion(
			L"d3d9.dll", REMIXAPI_VERSION_BASELINE, &api, &module, &version);
		if (!Succeeded(status)) {
			log::error("the Remix runtime (d3d9.dll) did not load, error {}", static_cast<int>(status));
			return nullptr;
		}

		Exports exports{};
		if (!exports.Resolve(module) || !api.UpdateLightDefinition || !api.SetGameValue || !api.DrawParticleBatch) {
			log::error("this Remix runtime is too old, Magnus needs one with a D3D11 host mode");
			return nullptr;
		}
		if (const auto registered = exports.registerDevice(device); !Succeeded(registered)) {
			log::error("the runtime refused the game's D3D11 device, error {}. Is its d3d11.dll beside SkyrimSE.exe?",
				static_cast<int>(registered));
			return nullptr;
		}
		log::info("attached to the Remix runtime, API {}.{}", REMIXAPI_VERSION_GET_MAJOR(version), REMIXAPI_VERSION_GET_MINOR(version));
		return std::unique_ptr<Runtime>(new Runtime(api, exports, device));
	}

	Runtime::Runtime(remixapi_Interface api, Exports exports, ID3D11Device* device) :
		api_(api), exports_(exports), device_(device)
	{}

	Microsoft::WRL::ComPtr<ID3D11Texture2D> Runtime::CopyForImport(ID3D11Texture2D* source, const D3D11_TEXTURE2D_DESC& description)
	{
		D3D11_TEXTURE2D_DESC copy = description;
		copy.Usage = D3D11_USAGE_DEFAULT;
		copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		copy.CPUAccessFlags = 0;
		copy.MiscFlags = 0;

		Microsoft::WRL::ComPtr<ID3D11Texture2D> target;
		if (FAILED(device_->CreateTexture2D(&copy, nullptr, &target)))
			return nullptr;
		Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
		device_->GetImmediateContext(&context);
		// The runtime clears new textures in a command list of its own. Unless that is sent first, it wipes the copy.
		context->Flush();
		context->CopyResource(target.Get(), source);
		return target;
	}

	Runtime::PreparedPicture Runtime::Prepare(ID3D11Texture2D* source, TextureUse use, std::uint32_t maxSize)
	{
		D3D11_TEXTURE2D_DESC description;
		source->GetDesc(&description);
		const auto import = ChooseImportFormat(description.Format, use);
		if (import.format == DXGI_FORMAT_UNKNOWN || description.ArraySize != 1 || description.SampleDesc.Count != 1)
			return {};

		PreparedPicture prepared{ .encoding = import.encoding, .image = source };
		const bool      shaderOnly = description.BindFlags == D3D11_BIND_SHADER_RESOURCE && description.MiscFlags == 0 &&
		                        description.CPUAccessFlags == 0 && description.Usage != D3D11_USAGE_STAGING;
		if (!shaderOnly)
			prepared.image = CopyForImport(source, description);
		if (!prepared.image || !Succeeded(exports_.prepareTexture(prepared.image.Get(), import.format, maxSize, &prepared.token)))
			return {};
		return prepared;
	}

	TextureRef Runtime::ImportTexture(ID3D11Texture2D* source, std::uint64_t hash, TextureUse use, std::uint32_t maxSize)
	{
		auto prepared = Prepare(source, use, maxSize);
		if (!prepared.token)
			return nullptr;
		remixapi_TextureHandle handle = nullptr;
		const auto             imported = exports_.importTexture(prepared.token, hash, prepared.encoding, &handle);
		exports_.releaseTexture(prepared.token);
		if (!Succeeded(imported) || !handle)
			return nullptr;
		return std::make_shared<Texture>(*this, handle, hash, source, std::move(prepared.image));
	}

	void Runtime::ReplacePicture(Texture& texture, ID3D11Texture2D* source, TextureUse use, std::uint32_t maxSize)
	{
		auto prepared = Prepare(source, use, maxSize);
		if (!prepared.token)
			return;
		const auto replaced = exports_.replaceTexture(prepared.token, texture.handle_, prepared.encoding);
		exports_.releaseTexture(prepared.token);
		if (!Succeeded(replaced))
			return;
		texture.source_ = source;
		texture.imported_ = std::move(prepared.image);
	}

	MaterialRef Runtime::CreateMaterial(MaterialDescription description)
	{
		const auto pathOf = [](const TextureRef& texture) { return texture ? texture->Path() : L""; };

		remixapi_MaterialInfoOpaqueEXT opaque{};
		opaque.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_OPAQUE_EXT;
		opaque.roughnessTexture = pathOf(description.roughnessMap);
		opaque.metallicTexture = pathOf(description.metalMap);
		opaque.heightTexture = L"";
		opaque.albedoConstant = kUntextured;
		opaque.opacityConstant = 1.0f;
		opaque.roughnessConstant = description.roughness;
		opaque.useDrawCallAlphaState = true;

		// A leaf shares its colour between its two sides. Brightened, its lit side stays as it was.
		const float                              litTint = ToDisplay(description.litShare * (1.0f + description.leafLight));
		remixapi_MaterialInfoOpaqueAlbedoTintEXT lit{};
		lit.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_OPAQUE_ALBEDO_TINT_EXT;
		lit.albedoTint = { litTint, litTint, litTint };
		if (litTint != 1.0f)
			opaque.pNext = &lit;

		constexpr float                          kThinWall = 0.01f;
		const float                              passedOn = description.leafLight / (1.0f + description.leafLight);
		remixapi_MaterialInfoOpaqueSubsurfaceEXT leaf{};
		leaf.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_OPAQUE_SUBSURFACE_EXT;
		leaf.pNext = opaque.pNext;
		leaf.subsurfaceTransmittanceTexture = leaf.subsurfaceThicknessTexture = leaf.subsurfaceRadiusTexture = L"";
		leaf.subsurfaceSingleScatteringAlbedoTexture = pathOf(description.albedo);
		leaf.subsurfaceTransmittanceColor = { 1.0f, 1.0f, 1.0f };
		leaf.subsurfaceMeasurementDistance = kThinWall;
		leaf.subsurfaceSingleScatteringAlbedo = { passedOn, passedOn, passedOn };
		if (description.leafLight > 0.0f)
			opaque.pNext = &leaf;

		remixapi_MaterialInfoDielectricSpecularEXT mirror{};
		mirror.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_DIELECTRIC_SPECULAR_EXT;
		mirror.pNext = opaque.pNext;
		mirror.bodySize = kReflectivityBodySize;
		mirror.revision = 3;
		mirror.dielectricSpecular = { description.reflectivity.x, description.reflectivity.y, description.reflectivity.z };
		if (description.glossInNormalAlpha)
			mirror.flags |= REMIXAPI_DIELECTRIC_SPECULAR_FLAG_LEVEL_IN_NORMAL_ALPHA;
		// It would also keep metal from mirroring its surroundings.
		if (description.glossInNormalAlpha && !description.metalMap)
			mirror.flags |= REMIXAPI_DIELECTRIC_SPECULAR_FLAG_DIRECT_ONLY;
		opaque.pNext = &mirror;

		remixapi_MaterialInfoSpecularOcclusionEXT crevices{};
		crevices.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_SPECULAR_OCCLUSION_EXT;
		crevices.pNext = opaque.pNext;
		crevices.bodySize = kCrevicesBodySize;
		crevices.revision = 1;
		crevices.occlusionConstant = description.openness;
		if (description.openness < 1.0f)
			opaque.pNext = &crevices;

		remixapi_MaterialInfoTranslucentAnimatedNormalEXT waves{};
		waves.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_TRANSLUCENT_ANIMATED_NORMAL_EXT;
		waves.bodySize = kWavesBodySize;
		waves.revision = 3;
		waves.flags = REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_MOTION | REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_SECONDARY_SCALE;
		std::ranges::copy(kWaveDrift, waves.primaryNormalMotion);
		std::ranges::copy(kSwellDrift, waves.secondaryNormalMotion);
		waves.secondaryNormalScale = kSwellScale;

		remixapi_MaterialInfoTranslucentEXT translucent{};
		translucent.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_TRANSLUCENT_EXT;
		translucent.pNext = &waves;
		translucent.refractiveIndex = kWaterRefraction;
		if (description.water) {
			const auto& look = *description.water;
			translucent.transmittanceColor = { look.transmittance.x, look.transmittance.y, look.transmittance.z };
			translucent.transmittanceMeasurementDistance = look.distance;
			if (look.current > 0.0f) {
				// The pattern moves against the motion of its coordinates.
				waves.primaryNormalMotion[0] = -look.current / kWaveTile;
				waves.primaryNormalMotion[1] = 0.0f;
				waves.secondaryNormalScale = kRiverLayerScale;
				waves.secondaryNormalMotion[0] = -look.current * kRiverLayerPace * kRiverLayerScale / kWaveTile;
				waves.secondaryNormalMotion[1] = 0.0f;
			}
			waves.flags |= REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY | REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_IN_SCATTER |
			               REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE | REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_SPARKLE;
			waves.normalIntensity = look.steepness;
			waves.inScatterColor[0] = look.scatter.x;
			waves.inScatterColor[1] = look.scatter.y;
			waves.inScatterColor[2] = look.scatter.z;
			waves.reflectionScale = look.mirror;
			waves.sparkleStrength = look.sparkle;
			waves.sparklePower = look.sparklePower;
		}

		remixapi_MaterialInfoLayersEXT layers = DescribeCoverings(description.coverings);
		if (layers.layerCount > 0) {
			layers.pNext = opaque.pNext;
			opaque.pNext = &layers;
		}

		remixapi_MaterialInfoCoverEXT settled{};
		if (description.settled) {
			settled = DescribeSettled(*description.settled);
			settled.pNext = opaque.pNext;
			opaque.pNext = &settled;
		}

		remixapi_MaterialInfo info{};
		info.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO;
		info.pNext = description.water ? static_cast<void*>(&translucent) : &opaque;
		info.hash = description.Hash();
		info.albedoTexture = pathOf(description.albedo);
		info.normalTexture = pathOf(description.normal);
		info.tangentTexture = L"";
		info.emissiveTexture = pathOf(description.emissive);
		info.emissiveIntensity = description.emissiveIntensity;
		info.spriteSheetRow = 1;
		info.spriteSheetCol = 1;
		info.filterMode = kFilterLinear;
		info.wrapModeU = description.clampU ? kWrapClamp : kWrapRepeat;
		info.wrapModeV = description.clampV ? kWrapClamp : kWrapRepeat;

		remixapi_MaterialHandle handle = nullptr;
		if (!Succeeded(api_.CreateMaterial(&info, &handle)) || !handle)
			return nullptr;
		return std::make_shared<Material>(*this, handle, std::move(description));
	}

	remixapi_ErrorCode Runtime::SubmitMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces,
		MeshUpdate update, remixapi_MeshHandle& handle)
	{
		std::vector<remixapi_MeshInfoSurfaceTriangles> triangles;
		triangles.reserve(surfaces.size());
		for (const auto& surface : surfaces) {
			auto& out = triangles.emplace_back();
			out.vertices_values = reinterpret_cast<const remixapi_HardcodedVertex*>(mesh.vertices.data());
			out.vertices_count = mesh.vertices.size();
			out.indices_values = surface.indices.data();
			out.indices_count = surface.indices.size();
			out.material = surface.material ? surface.material->Handle() : nullptr;
			if (mesh.Skinned()) {
				out.skinning_hasvalue = true;
				out.skinning_value.bonesPerVertex = kBonesPerVertex;
				out.skinning_value.blendWeights_values = mesh.boneWeights.data();
				out.skinning_value.blendWeights_count = static_cast<std::uint32_t>(mesh.boneWeights.size());
				out.skinning_value.blendIndices_values = mesh.boneIndices.data();
				out.skinning_value.blendIndices_count = static_cast<std::uint32_t>(mesh.boneIndices.size());
			}
		}

		remixapi_MeshInfoRefreshGeometryEXT refresh{};
		refresh.sType = REMIXAPI_STRUCT_TYPE_MESH_INFO_REFRESH_GEOMETRY_EXT;

		remixapi_MeshInfo info{};
		info.sType = REMIXAPI_STRUCT_TYPE_MESH_INFO;
		info.pNext = update == MeshUpdate::kRefresh ? &refresh : nullptr;
		info.hash = hash;
		info.surfaces_values = triangles.data();
		info.surfaces_count = static_cast<std::uint32_t>(triangles.size());
		return api_.CreateMesh(&info, &handle);
	}

	MeshRef Runtime::CreateMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces)
	{
		remixapi_MeshHandle handle = nullptr;
		if (const auto status = SubmitMesh(hash, mesh, surfaces, MeshUpdate::kCreate, handle); !Succeeded(status) || !handle) {
			log::debug("a mesh of {} vertices was refused, error {}", mesh.vertices.size(), static_cast<int>(status));
			return nullptr;
		}
		std::vector<MaterialRef> materials;
		for (const auto& surface : surfaces)
			materials.push_back(surface.material);
		return std::make_shared<Mesh>(*this, handle, std::move(materials));
	}

	bool Runtime::RefreshMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces)
	{
		remixapi_MeshHandle handle = nullptr;
		return Succeeded(SubmitMesh(hash, mesh, surfaces, MeshUpdate::kRefresh, handle));
	}

	Runtime::RetainedHandle Runtime::CreateRetained(const Mesh& mesh, const Affine& transform, const InstanceLook& look, std::span<const Affine> copies)
	{
		auto blend = DescribeBlend(look);

		auto many = DescribeCopies(copies);
		if (!copies.empty())
			blend.pNext = &many;

		const auto     info = DescribeInstance(mesh, transform, look, &blend);
		RetainedHandle handle = 0;
		return Succeeded(exports_.createRetained(&info, &handle)) ? handle : 0;
	}

	void Runtime::LeanRetained(RetainedHandle handle, const GrassLean& lean, const Mesh& mesh, const Affine& transform, const InstanceLook& look,
		std::span<const Affine> copies)
	{
		auto wind = DescribeWind(lean);
		auto many = DescribeCopies(copies);
		auto blend = DescribeBlend(look);
		many.pNext = &wind;
		blend.pNext = &many;
		const auto info = DescribeInstance(mesh, transform, look, &blend);
		exports_.describeRetained(handle, &info);
	}

	void Runtime::FlutterRetained(RetainedHandle handle, const LeafFlutter& flutter, const Mesh& mesh, const Affine& transform, const InstanceLook& look)
	{
		auto wind = DescribeWind(flutter);
		auto blend = DescribeBlend(look);
		blend.pNext = &wind;
		const auto info = DescribeInstance(mesh, transform, look, &blend);
		exports_.describeRetained(handle, &info);
	}

	void Runtime::RestyleRetained(RetainedHandle handle, const Mesh& mesh, const Affine& transform, const InstanceLook& look,
		std::span<const Affine> copies)
	{
		auto blend = DescribeBlend(look);
		auto many = DescribeCopies(copies);
		if (!copies.empty())
			blend.pNext = &many;
		const auto info = DescribeInstance(mesh, transform, look, &blend);
		exports_.describeRetained(handle, &info);
	}

	void Runtime::DestroyRetained(RetainedHandle handle)
	{
		std::erase_if(retainedUpdates_, [handle](const auto& update) { return update.handle == handle; });
		exports_.destroyRetained(&handle, 1);
	}

	void Runtime::MoveRetained(RetainedHandle handle, const Affine& transform)
	{
		retainedUpdates_.push_back({ handle, ToTransform(transform), REMIXAPI_RETAINED_UPDATE_TRANSFORM, true });
	}

	void Runtime::ShowRetained(RetainedHandle handle, bool visible)
	{
		retainedUpdates_.push_back({ handle, {}, REMIXAPI_RETAINED_UPDATE_VISIBILITY, visible });
	}

	void Runtime::FlushRetainedUpdates()
	{
		if (!retainedUpdates_.empty())
			exports_.updateRetained(retainedUpdates_.data(), static_cast<std::uint32_t>(retainedUpdates_.size()));
		retainedUpdates_.clear();
	}

	void Runtime::DrawRetained(Vec3 tracedOrigin)
	{
		FlushRetainedUpdates();
		const float origin[3]{ tracedOrigin.x, tracedOrigin.y, tracedOrigin.z };
		exports_.drawRetained(origin);
	}

	void Runtime::SetCamera(const Camera& camera, CameraOf what)
	{
		remixapi_CameraInfoParameterizedEXT lens{};
		lens.sType = REMIXAPI_STRUCT_TYPE_CAMERA_INFO_PARAMETERIZED_EXT;
		lens.position = ToFloat3D(camera.position);
		lens.forward = ToFloat3D(camera.forward);
		lens.up = ToFloat3D(camera.up);
		lens.right = ToFloat3D(camera.right);
		lens.fovYInDegrees = std::clamp(camera.verticalFov, kVerticalFovMin, kVerticalFovMax);
		lens.aspect = camera.aspect;
		lens.nearPlane = camera.nearPlane;
		lens.farPlane = camera.farPlane;

		remixapi_CameraInfo info{};
		info.sType = REMIXAPI_STRUCT_TYPE_CAMERA_INFO;
		info.pNext = &lens;
		info.type = what == CameraOf::kHands ? REMIXAPI_CAMERA_TYPE_VIEW_MODEL : REMIXAPI_CAMERA_TYPE_WORLD;
		api_.SetupCamera(&info);
	}

	void Runtime::Draw(const Mesh& mesh, const Affine& transform, const InstanceLook& look)
	{
		auto       blend = DescribeBlend(look);
		const auto info = DescribeInstance(mesh, transform, look, &blend);
		api_.DrawInstance(&info);
	}

	void Runtime::DrawSkinned(const Mesh& mesh, std::span<const Affine> bones, const Affine& transform, const InstanceLook& look)
	{
		auto blend = DescribeBlend(look);

		remixapi_InstanceInfoBoneTransformsEXT pose{};
		pose.sType = REMIXAPI_STRUCT_TYPE_INSTANCE_INFO_BONE_TRANSFORMS_EXT;
		pose.pNext = &blend;
		pose.boneTransforms_values = reinterpret_cast<const remixapi_Transform*>(bones.data());
		pose.boneTransforms_count = static_cast<std::uint32_t>(bones.size());

		const auto info = DescribeInstance(mesh, transform, look, &pose);
		api_.DrawInstance(&info);
	}

	void Runtime::DrawParticles(const ParticleBatch& batch)
	{
		if (!batch.texture || batch.vertices.empty())
			return;
		const auto world = ToTransform(TracedAxes());

		remixapi_ParticleBatchInfo info{};
		info.sType = REMIXAPI_STRUCT_TYPE_PARTICLE_BATCH_INFO;
		info.vertices = reinterpret_cast<const remixapi_ParticleVertex*>(batch.vertices.data());
		info.quadCount = static_cast<std::uint32_t>(batch.vertices.size() / 4);
		info.blendMode = batch.additive ? REMIXAPI_PARTICLE_BLEND_ADDITIVE : REMIXAPI_PARTICLE_BLEND_ALPHA;
		info.flags = REMIXAPI_PARTICLE_BATCH_FLAG_MATERIAL_EMISSION | (batch.lit ? 0 : REMIXAPI_PARTICLE_BATCH_FLAG_UNLIT) |
		             (batch.clampU ? REMIXAPI_PARTICLE_BATCH_FLAG_CLAMP_U : 0) | (batch.clampV ? REMIXAPI_PARTICLE_BATCH_FLAG_CLAMP_V : 0);
		info.texture = batch.texture->Hash();
		std::memcpy(info.transform, world.matrix, sizeof(info.transform));
		std::ranges::fill(info.emission, batch.emission);
		info.softDistance = batch.softDistance;
		// The runtime takes this light from the blue of the sky's zenith. In full it turns grey smoke blue.
		constexpr float kSkyShare = 0.35f;
		info.skyLight = batch.lit ? kSkyShare : 0.0f;
		if (const auto status = api_.DrawParticleBatch(&info); !Succeeded(status) && !std::exchange(particlesRefused_, true))
			log::error("the runtime refused particles, error {}", static_cast<int>(status));
	}

	remixapi_LightHandle Runtime::CreateLight(std::uint64_t hash, Vec3 position, const SphereEmitter& emitter)
	{
		const SphereLight    light(hash, position, emitter);
		remixapi_LightHandle handle = nullptr;
		return Succeeded(api_.CreateLight(&light.info, &handle)) ? handle : nullptr;
	}

	void Runtime::UpdateLight(remixapi_LightHandle handle, std::uint64_t hash, Vec3 position, const SphereEmitter& emitter)
	{
		const SphereLight light(hash, position, emitter);
		api_.UpdateLightDefinition(handle, &light.info);
	}

	void Runtime::DrawLight(remixapi_LightHandle light)
	{
		api_.DrawLightInstance(light);
	}

	void Runtime::DestroyLight(remixapi_LightHandle light)
	{
		api_.DestroyLight(light);
	}

	void Runtime::SetOption(const char* key, const char* value)
	{
		api_.SetConfigVariable(key, value);
	}

	void Runtime::SetOption(const char* key, float value)
	{
		SetOption(key, std::format("{:.4f}", value).c_str());
	}

	void Runtime::SetGameValue(const char* key, const char* value)
	{
		api_.SetGameValue(key, value);
	}

	bool Runtime::Render(ID3D11Texture2D* target, bool trace)
	{
		return Succeeded(exports_.render(target, trace));
	}
}
