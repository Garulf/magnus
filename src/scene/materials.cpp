#include "scene/materials.h"

#include "core/color.h"
#include "core/gloss.h"
#include "core/hash.h"
#include "log.h"
#include "scene/game.h"

#include <RE/B/BSLightingShaderMaterialEnvmap.h>
#include <RE/B/BSMultiIndexTriShape.h>
#include <RE/M/Misc.h>
#include <RE/S/Setting.h>
#include <RE/S/State.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <ranges>

namespace magnus
{
	namespace
	{
		using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
		using Feature = RE::BSShaderMaterial::Feature;

		// Bits of the game's clamp mode: which axes repeat.
		constexpr std::int32_t kRepeatV = 1 << 0;
		constexpr std::int32_t kRepeatU = 1 << 1;

		// The game lets only surfaces with a specular colour shine. All others would show a veil of sky here.
		constexpr Vec3 kDull{ 0.004f, 0.004f, 0.004f };
		// The game's soil mirrors nothing, but the runtime gives layered ground a reflectivity of its own.
		constexpr float kSoilOpenness = 0.05f;

		// The game may show a picture before it is filled.
		constexpr std::uint64_t kFramesToFill = 120;

		constexpr std::uint32_t kRed = 0;
		constexpr std::uint32_t kAlpha = 3;

		std::uint64_t IdentityOf(const RE::NiSourceTexture* picture)
		{
			return MixHash(reinterpret_cast<std::uintptr_t>(picture), reinterpret_cast<std::uintptr_t>(game::TextureOf(picture)));
		}

		RE::NiPointer<RE::NiSourceTexture> Keep(const RE::NiSourceTexture* picture)
		{
			return RE::NiPointer{ const_cast<RE::NiSourceTexture*>(picture) };
		}

		float EmissiveStrength(const RE::BSLightingShaderProperty& property)
		{
			// The game takes the first flag away from windows, which glow with the weather.
			if (!property.flags.any(Flag::kOwnEmit, Flag::kExternalEmittance) || !property.emissiveColor)
				return 0.0f;
			const auto& color = *property.emissiveColor;
			return std::max({ color.red, color.green, color.blue, 0.0f }) * std::max(property.emissiveMult, 0.0f);
		}
	}

	bool IsTerrain(const RE::BSShaderMaterial& material)
	{
		const auto feature = material.GetFeature();
		return feature == Feature::kMultiTexLand || feature == Feature::kMultiTexLandLODBlend;
	}

	bool IsCovered(const RE::BSLightingShaderProperty& property)
	{
		return property.flags.any(Flag::kProjectedUV) && !property.flags.any(Flag::kSkinned);
	}

	bool IsLeaf(const RE::BSLightingShaderProperty& property)
	{
		// The large trees bend in the wind by bones, but on people soft light is not that of leaves.
		const bool grows = property.flags.any(Flag::kTreeAnim) || !property.flags.any(Flag::kSkinned);
		return grows && property.flags.any(Flag::kSoftLighting) && property.flags.any(Flag::kTwoSided);
	}

	std::optional<LaidOn> LaidOnOf(const RE::BSGeometry& shape)
	{
		static const REL::Relocation<const RE::NiRTTI*> lighting{ RE::NiRTTI_BSLightingShaderProperty };
		if (shape.GetType() != RE::BSGeometry::Type::kMultiIndexTriShape)
			return std::nullopt;
		const auto& data = static_cast<const RE::BSMultiIndexTriShape&>(shape).GetMultiIndexTrishapeMaterialData();
		const auto* property = data.additionalShaderProperty.get();
		if (!property || property->GetRTTI() != lighting.get() || !property->material)
			return std::nullopt;
		const auto& numbers = data.materialParams;
		return LaidOn{ static_cast<const RE::BSLightingShaderMaterialBase*>(property->material), { numbers.red, numbers.green, numbers.blue, numbers.alpha }, data.materialScale };
	}

	std::uint64_t GlowHash(const RE::BSLightingShaderProperty& property)
	{
		constexpr float kWindowSteps = 8.0f;
		constexpr float kDimmest = 1.0f / 16.0f;
		const float     strength = std::min(EmissiveStrength(property), 1e6f);
		if (property.flags.any(Flag::kExternalEmittance))
			return static_cast<std::uint64_t>(strength * kWindowSteps);
		// A flickering ember counts only when it gets twice as bright, or each flicker would build it again.
		return strength > kDimmest ? static_cast<std::uint64_t>(std::log2(strength / kDimmest)) + 1 : 0;
	}

	bool IsSkin(const RE::BSShaderMaterial& material)
	{
		const auto feature = material.GetFeature();
		return feature == Feature::kFaceGen || feature == Feature::kFaceGenRGBTint;
	}

	std::uint64_t SkinToneHash(const RE::BSLightingShaderMaterialBase& material)
	{
		if (material.GetFeature() == Feature::kFaceGen) {
			const auto& face = static_cast<const RE::BSLightingShaderMaterialFacegen&>(material);
			return MixHash(IdentityOf(face.tintTexture.get()), IdentityOf(face.detailTexture.get()));
		}
		const auto tint = game::ToVec3(static_cast<const RE::BSLightingShaderMaterialFacegenTint&>(material).tintColor);
		return HashBytes(&tint, sizeof(tint));
	}

	MaterialLibrary::MaterialLibrary(Runtime& runtime, const Settings& settings) :
		runtime_(runtime), settings_(settings)
	{}

	TextureRef MaterialLibrary::Import(const RE::NiSourceTexture* texture, TextureUse use)
	{
		auto* source = game::TextureOf(texture);
		if (!source)
			return nullptr;

		// A live entry holds its source texture, so the address cannot name another one meanwhile.
		const auto key = MixHash(reinterpret_cast<std::uintptr_t>(source), static_cast<std::uint64_t>(use));
		auto&      entry = textures_[key];
		if (auto shared = entry.lock())
			return shared;

		const auto hash = MixHash(HashText(game::NameOf(texture)), key);
		auto       imported = runtime_.ImportTexture(source, hash, use, static_cast<std::uint32_t>(settings_.maxTextureSize));
		entry = imported;
		return imported;
	}

	SettledCover MaterialLibrary::ImportSettled(const RE::BSLightingShaderProperty& property)
	{
		constexpr float kThickenedFarAway = 2.5f;
		const auto      setting = [](const char* name) {
			const auto* found = RE::GetINISetting(name);
			const float value = found ? found->GetFloat() : 1.0f;
			return std::isfinite(value) && value > 0.0f ? value : 1.0f;
		};
		const auto& numbers = property.projectedUVParams;
		const auto& color = property.projectedUVColor;
		const auto* pictures = RE::BSGraphics::State::GetSingleton();
		const bool  farAway = property.flags.any(Flag::kHDLODObjects);

		SettledCover settled;
		settled.rule = CoverRuleFrom({ numbers.red, numbers.green, numbers.blue, numbers.alpha });
		settled.tint = { color.red, color.green, color.blue };
		settled.albedo = Import(pictures->defaultTextureProjDiffuseMap.get(), TextureUse::kColor);
		settled.noise = Import(pictures->defaultTextureProjNoiseMap.get(), TextureUse::kValues);
		settled.pictureTiling = setting("fProjectedUVDiffuseNormalTilingScale:Display");
		settled.heldOffByAlpha = !farAway;
		settled.thickenedByAlpha = farAway ? kThickenedFarAway : 0.0f;
		log::debug("cover: colour ({:.2f}, {:.2f}, {:.2f}), from {:.2f}, noise {:.2f}, {:.4f} tiles per unit, pictures {} {}, tiling {:.2f}",
			color.red, color.green, color.blue, settled.rule.threshold, settled.rule.noiseAmount, settled.rule.tilesPerUnit, settled.albedo != nullptr,
			settled.noise != nullptr, settled.pictureTiling);
		return settled;
	}

	SettledCover MaterialLibrary::ImportSettled(const LaidOn& laidOn)
	{
		// The game cuts it off sharply. A little softness keeps its rim from flickering.
		constexpr float kRim = 0.04f;
		SettledCover    settled;
		settled.rule = CoverRuleFrom(laidOn.numbers);
		settled.albedo = Import(laidOn.material->diffuseTexture.get(), TextureUse::kColor);
		settled.normal = Import(laidOn.material->normalTexture.get(), TextureUse::kNormal);
		settled.noise = Import(RE::BSGraphics::State::GetSingleton()->defaultTextureProjNoiseMap.get(), TextureUse::kValues);
		settled.pictureTiling = PictureTiling(laidOn.picturesPerUnit, laidOn.numbers.noiseTiling);
		settled.heldOffByAlpha = true;
		settled.edge = kRim;
		log::debug("laid on: {}, from {:.2f}, noise {:.2f}, {:.4f} noise and {:.4f} pictures per unit", game::NameOf(laidOn.material->diffuseTexture.get()),
			settled.rule.threshold, settled.rule.noiseAmount, settled.rule.tilesPerUnit, laidOn.picturesPerUnit);
		return settled;
	}

	MaterialRef MaterialLibrary::Share(MaterialDescription description)
	{
		auto& entry = materials_[description.Hash()];
		if (auto shared = entry.lock())
			return shared;
		auto created = runtime_.CreateMaterial(std::move(description));
		entry = created;
		return created;
	}

	MaterialRef MaterialLibrary::For(const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material, const std::optional<LaidOn>& laidOn, float litShare,
		const BareSurface& surface)
	{
		MaterialDescription description;
		description.litShare = litShare;
		description.roughness = settings_.roughness;
		const auto* picture = material.diffuseTexture.get();
		description.albedo = IsSkin(material)      ? ImportSkin(material) :
		                     IsSnowyTree(property) ? ImportSnowyBranches(picture) :
		                                             Import(picture, TextureUse::kColor);
		description.normal = property.flags.any(Flag::kModelSpaceNormals) ? ImportRelief(material.normalTexture.get(), surface) :
		                                                                    Import(material.normalTexture.get(), TextureUse::kNormal);
		ApplyGloss(description, property, material);
		ApplyMirror(description, property, material);
		if (IsCovered(property))
			description.settled = ImportSettled(property);
		else if (laidOn)
			description.settled = ImportSettled(*laidOn);
		if (description.settled)
			description.settled->roughness = settings_.roughness;
		if (IsLeaf(property))
			description.leafLight = LightThroughLeaves(material.subSurfaceLightRolloff) * settings_.leafLight;
		description.clampU = !(material.textureClampMode & kRepeatU);
		description.clampV = !(material.textureClampMode & kRepeatV);

		if (const float strength = EmissiveStrength(property); strength > 0.0f) {
			const bool glowMap = material.GetFeature() == Feature::kGlowMap;
			description.emissive = glowMap ?
				Import(static_cast<const RE::BSLightingShaderMaterialGlowmap&>(material).glowTexture.get(), TextureUse::kColor) :
				description.albedo;
			description.emissiveIntensity = description.emissive ? strength * (property.flags.any(Flag::kOwnEmit) ? settings_.glow : settings_.windowGlow) : 0.0f;
		}
		return Share(std::move(description));
	}

	Covering MaterialLibrary::ImportGround(const RE::BSLightingShaderMaterialLandscape& material, std::size_t layer)
	{
		const auto* diffuse = layer == 0 ? material.diffuseTexture.get() : material.landscapeDiffuseTexture[layer - 1].get();
		const auto* normal = layer == 0 ? material.normalTexture.get() : material.landscapeNormalTexture[layer - 1].get();
		return { Import(diffuse, TextureUse::kColor), Import(normal, TextureUse::kNormal) };
	}

	MaterialRef MaterialLibrary::ForTerrain(const RE::BSLightingShaderMaterialLandscape& material, const BlendedLayers& layers)
	{
		const auto ground = ImportGround(material, layers.front());

		MaterialDescription description;
		description.roughness = settings_.roughness;
		description.reflectivity = kDull;
		description.openness = kSoilOpenness;
		description.albedo = ground.albedo;
		description.normal = ground.normal;
		for (const auto layer : layers | std::views::drop(1)) {
			auto covering = ImportGround(material, layer);
			description.coverings.push_back(covering.albedo ? std::move(covering) : ground);
		}
		return Share(std::move(description));
	}

	MaterialRef MaterialLibrary::ForWater(const RE::BSWaterShaderMaterial& material, float current)
	{
		const auto deep = RE::NiColor{ material.deepWaterColor.red, material.deepWaterColor.green, material.deepWaterColor.blue };

		MaterialDescription description;
		const bool  flows = current > 0.0f;
		const auto* ripples = flows && game::ViewOf(material.normalTexture4.get()) ? material.normalTexture4.get() : material.normalTexture1.get();
		description.normal = Import(ripples, TextureUse::kNormal);
		description.water = LookOf({
			.shallowColor = game::ToVec3(material.shallowWaterColor),
			.deepColor = game::ToVec3(deep),
			.fogDepth = material.aboveWaterFogDistFar,
			.fresnel = material.fresnelAmount,
			.sparkleStrength = material.sunSparkleMagnitude,
			.sparklePower = material.sunSparklePower,
		});
		description.water->current = current;
		description.water->steepness = SteepnessOf(std::to_array(material.amplitudeA), flows);
		const auto& look = *description.water;
		log::debug("water: fog {:.0f}, fresnel {:.2f}, sparkle {:.2f} to the power of {:.0f}, waves {:.0f} {:.0f} {:.0f} by {:.2f} {:.2f} {:.2f}, scroll ({:.3f}, {:.3f}); mirror {:.1f}, glints {:.2f}, ripples of '{}' by {:.2f}",
			material.aboveWaterFogDistFar, material.fresnelAmount, material.sunSparkleMagnitude, material.sunSparklePower,
			material.uvScaleA[0], material.uvScaleA[1], material.uvScaleA[2], material.amplitudeA[0], material.amplitudeA[1], material.amplitudeA[2],
			material.normalScroll1.x, material.normalScroll1.y, look.mirror, look.sparkle, game::NameOf(ripples), look.steepness);
		return Share(std::move(description));
	}

	TextureRef MaterialLibrary::ImportSkin(const RE::BSLightingShaderMaterialBase& material)
	{
		const auto* plain = material.diffuseTexture.get();
		if (!game::ViewOf(plain))
			return Import(plain, TextureUse::kColor);

		const auto key = MixHash(MixHash(HashText("skin"), IdentityOf(plain)), SkinToneHash(material));
		if (auto shared = textures_[key].lock())
			return shared;

		const RE::NiSourceTexture* paint = nullptr;
		const RE::NiSourceTexture* detail = nullptr;
		Vec3                       tint{ 1.0f, 1.0f, 1.0f };
		if (material.GetFeature() == Feature::kFaceGen) {
			const auto& face = static_cast<const RE::BSLightingShaderMaterialFacegen&>(material);
			paint = face.tintTexture.get();
			detail = face.detailTexture.get();
		} else {
			tint = game::ToVec3(static_cast<const RE::BSLightingShaderMaterialFacegenTint&>(material).tintColor);
		}
		log::debug("skin '{}': tint ({:.2f}, {:.2f}, {:.2f}), paint {}, detail {}", game::NameOf(plain), tint.x, tint.y, tint.z,
			game::ViewOf(paint) != nullptr, game::ViewOf(detail) != nullptr);
		auto painted = ImportPainted(key, TextureUse::kColor, static_cast<std::uint32_t>(settings_.maxTextureSize), { Keep(plain), Keep(paint), Keep(detail) },
			[this, plain, paint, detail, tint]() -> TextureBaker::Picture {
				auto* view = game::ViewOf(plain);
				return view ? baker_.BakeSkin(*view, { tint, game::ViewOf(paint), game::ViewOf(detail) }) : nullptr;
			});
		return painted ? painted : Import(plain, TextureUse::kColor);
	}

	TextureRef MaterialLibrary::ImportRelief(const RE::NiSourceTexture* directions, const BareSurface& surface)
	{
		auto* view = game::ViewOf(directions);
		if (!view || !settings_.relief)
			return nullptr;
		auto key = MixHash(HashText("relief"), IdentityOf(directions));
		key = HashBytes(surface.vertices.data(), surface.vertices.size_bytes(), key);
		if (auto shared = textures_[key].lock())
			return shared;
		Microsoft::WRL::ComPtr<ID3D11Device> device;
		view->GetDevice(&device);
		auto relief = ImportPainted(key, TextureUse::kNormal, 0, { Keep(directions) },
			[this, directions, body = TextureBaker::Upload(*device.Get(), surface.vertices, surface.indices)]() -> TextureBaker::Picture {
				auto* now = game::ViewOf(directions);
				return now ? baker_.BakeRelief(*now, body) : nullptr;
			});
		log::debug("relief of '{}' for {} corners: {}", game::NameOf(directions), surface.indices.size(), relief != nullptr);
		return relief;
	}

	void MaterialLibrary::ApplyGloss(MaterialDescription& description, const RE::BSLightingShaderProperty& property,
		const RE::BSLightingShaderMaterialBase& material)
	{
		if (!settings_.gloss || !property.flags.any(Flag::kSpecular) || property.flags.any(Flag::kLODObjects, Flag::kHDLODObjects, Flag::kLODLandscape)) {
			description.reflectivity = kDull;
			return;
		}

		// Skin has its mask in a texture of its own, since its normal maps are of another kind.
		if (property.flags.any(Flag::kModelSpaceNormals)) {
			const auto range = GlossFrom(material.specularPower, settings_.roughness);
			if (range.Varies())
				description.roughnessMap = ImportValues(material.specularBackLightingTexture.get(), { kRed, range.dull, range.shiny });
			return;
		}

		const auto highlight = HighlightFrom({ material.specularPower, material.specularColorScale, game::ToVec3(material.specularColor) }, settings_.roughness);
		description.roughness = highlight.roughness;
		description.glossInNormalAlpha = true;
		// 0 would mean the usual reflectivity to the runtime.
		description.reflectivity = { std::max(highlight.reflectivity.x, kDull.x), std::max(highlight.reflectivity.y, kDull.y), std::max(highlight.reflectivity.z, kDull.z) };
		log::debug("highlight of '{}': power {:.0f}, strength {:.2f}, roughness {:.2f}, reflectivity {:.3f}", game::NameOf(material.normalTexture.get()),
			material.specularPower, material.specularColorScale, highlight.roughness, highlight.reflectivity.y);
	}

	void MaterialLibrary::ApplyMirror(MaterialDescription& description, const RE::BSLightingShaderProperty& property,
		const RE::BSLightingShaderMaterialBase& material)
	{
		if (material.GetFeature() != Feature::kEnvironmentMap || property.flags.any(Flag::kLODObjects, Flag::kHDLODObjects))
			return;
		const auto& mirror = static_cast<const RE::BSLightingShaderMaterialEnvmap&>(material);
		const float strength = mirror.envMapScale * settings_.metal;
		if (!std::isfinite(strength) || strength <= 0.0f)
			return;
		const bool  ownMask = game::ViewOf(mirror.envMaskTexture.get()) != nullptr;
		const auto* mask = ownMask ? mirror.envMaskTexture.get() : material.normalTexture.get();
		const auto  channel = ownMask ? kRed : kAlpha;
		if (!ownMask && property.flags.any(Flag::kModelSpaceNormals))
			return;

		// The game adds a painted room to the colour of metal, and all light falls on that sum as on paint. One half stays
		// paint here, so that a lamp lights up the whole of a blade, and the other mirrors what is really around.
		constexpr float kMirrored = 0.5f;
		description.albedo = ImportMirroring(material.diffuseTexture.get(), mirror.envTexture.get(), mask, channel, strength);
		description.metalMap = ImportValues(mask, { channel, 0.0f, std::min(ToDisplay(strength), 1.0f) * kMirrored, 1.0f / kDisplayGamma });
		log::debug("mirror of '{}': room {}, strength {:.2f}, mask {}", game::NameOf(material.diffuseTexture.get()), game::NameOf(mirror.envTexture.get()),
			mirror.envMapScale, game::NameOf(mask));
	}

	TextureRef MaterialLibrary::ImportMirroring(const RE::NiSourceTexture* metal, const RE::NiSourceTexture* room, const RE::NiSourceTexture* mask,
		std::uint32_t channel, float strength)
	{
		if (!game::ViewOf(metal) || !game::ViewOf(room) || !game::ViewOf(mask))
			return Import(metal, TextureUse::kColor);
		auto key = MixHash(MixHash(HashText("mirror"), IdentityOf(metal)), MixHash(IdentityOf(room), IdentityOf(mask)));
		key = MixHash(key, std::uint64_t{ std::bit_cast<std::uint32_t>(strength) } << 32 | channel);
		if (auto shared = textures_[key].lock())
			return shared;
		auto painted = ImportPainted(key, TextureUse::kColor, static_cast<std::uint32_t>(settings_.maxTextureSize), { Keep(metal), Keep(room), Keep(mask) },
			[this, metal, room, mask, channel, strength]() -> TextureBaker::Picture {
				auto* metalView = game::ViewOf(metal);
				auto* roomView = game::ViewOf(room);
				auto* maskView = game::ViewOf(mask);
				return metalView && roomView && maskView ? baker_.BakeMirror(*metalView, { *roomView, *maskView, channel, strength }) : nullptr;
			});
		return painted ? painted : Import(metal, TextureUse::kColor);
	}

	TextureRef MaterialLibrary::ImportValues(const RE::NiSourceTexture* picture, const TextureBaker::Ramp& ramp)
	{
		if (!game::ViewOf(picture))
			return nullptr;
		auto key = MixHash(HashText("values"), IdentityOf(picture));
		key = MixHash(key, std::uint64_t{ std::bit_cast<std::uint32_t>(ramp.white) } << 32 | std::bit_cast<std::uint32_t>(ramp.black));
		key = MixHash(key, std::uint64_t{ std::bit_cast<std::uint32_t>(ramp.exponent) } << 32 | ramp.channel);
		if (auto shared = textures_[key].lock())
			return shared;
		return ImportPainted(key, TextureUse::kValues, 0, { Keep(picture) }, [this, picture, ramp]() -> TextureBaker::Picture {
			auto* view = game::ViewOf(picture);
			return view ? baker_.BakeValues(*view, ramp) : nullptr;
		});
	}

	TextureRef MaterialLibrary::ImportThroughPalette(const EffectSource& effect, const TextureBaker::Lookup& lookup)
	{
		const auto* mask = effect.Picture();
		const auto* palette = effect.Palette();
		if (!game::ViewOf(mask) || !game::ViewOf(palette))
			return Import(mask, TextureUse::kColor);

		auto key = MixHash(IdentityOf(mask), IdentityOf(palette));
		key = MixHash(key, std::bit_cast<std::uint32_t>(lookup.row));
		key = MixHash(key, std::bit_cast<std::uint32_t>(lookup.opacityRow));
		key = MixHash(key, (lookup.color ? 1u : 0u) | (lookup.opacity ? 2u : 0u) | (lookup.bandsByOpacity ? 4u : 0u) | std::uint64_t{ lookup.bands } << 3);
		if (auto shared = textures_[key].lock())
			return shared;

		auto painted = ImportPainted(key, TextureUse::kColor, static_cast<std::uint32_t>(settings_.maxTextureSize), { Keep(mask), Keep(palette) },
			[this, mask, palette, lookup]() -> TextureBaker::Picture {
				auto* maskView = game::ViewOf(mask);
				auto* paletteView = game::ViewOf(palette);
				return maskView && paletteView ? baker_.BakePalette(*maskView, *paletteView, lookup) : nullptr;
			});
		return painted ? painted : Import(mask, TextureUse::kColor);
	}

	MaterialRef MaterialLibrary::ForEffect(const EffectSource& effect, float vertexRed, float opacityLine)
	{
		const TextureBaker::Lookup lookup{ .row = effect.PaletteRow(vertexRed), .color = effect.Has(Flag::kGrayscaleToPaletteColor),
			.opacity = effect.DissolvesByPalette(), .opacityRow = opacityLine };

		MaterialDescription description;
		description.roughness = settings_.roughness;
		description.reflectivity = kDull;
		description.albedo = effect.Palette() ? ImportThroughPalette(effect, lookup) : Import(effect.Picture(), TextureUse::kColor);
		description.litShare = effect.LitShare();
		if (description.litShare < 1.0f) {
			description.emissive = description.albedo;
			description.emissiveIntensity = SplitBrightness(effect.Brightness()).intensity * (1.0f - description.litShare);
		}
		description.clampU = effect.ClampsU();
		description.clampV = effect.ClampsV();
		return Share(std::move(description));
	}

	MaterialRef MaterialLibrary::ForEmbers(const EffectSource& effect)
	{
		// Still red in full daylight.
		constexpr float kSeenByDay = 2.0f;

		MaterialDescription description;
		description.roughness = settings_.roughness;
		description.reflectivity = kDull;
		description.albedo = ImportSpots(effect.Picture());
		description.litShare = kLitByOwnLamp;
		description.emissive = description.albedo;
		description.emissiveIntensity = kSeenByDay;
		description.clampU = effect.ClampsU();
		description.clampV = effect.ClampsV();
		return Share(std::move(description));
	}

	TextureRef MaterialLibrary::ImportSpots(const RE::NiSourceTexture* picture)
	{
		return ImportChanged(picture, "spots", { .darkIsClear = true });
	}

	TextureRef MaterialLibrary::ImportSnowyBranches(const RE::NiSourceTexture* picture)
	{
		return ImportChanged(picture, "snowy", { .gain = branches_[picture].gain.value_or(1.0f) });
	}

	TextureRef MaterialLibrary::ImportChanged(const RE::NiSourceTexture* picture, std::string_view change, const TextureBaker::Lookup& lookup)
	{
		if (!game::ViewOf(picture))
			return Import(picture, TextureUse::kColor);
		const auto key = MixHash(HashText(change), IdentityOf(picture));
		if (auto shared = textures_[key].lock())
			return shared;
		auto painted = ImportPainted(key, TextureUse::kColor, static_cast<std::uint32_t>(settings_.maxTextureSize), { Keep(picture) },
			[this, picture, lookup]() -> TextureBaker::Picture {
				auto* view = game::ViewOf(picture);
				return view ? baker_.BakePalette(*view, *view, lookup) : nullptr;
			});
		return painted ? painted : Import(picture, TextureUse::kColor);
	}

	MaterialRef MaterialLibrary::ForCopies(const RE::NiSourceTexture* picture)
	{
		MaterialDescription description;
		description.roughness = settings_.roughness;
		description.reflectivity = kDull;
		description.albedo = Import(picture, TextureUse::kColor);
		description.clampU = description.clampV = true;
		return Share(std::move(description));
	}

	ParticlePicture MaterialLibrary::ForParticles(const EffectSource& effect, float particleRed)
	{
		constexpr std::uint32_t kBands = 8;
		constexpr UINT          kTallestBand = 1024;
		if (!effect.Palette())
			return { Import(effect.Picture(), TextureUse::kColor), 0 };

		D3D11_TEXTURE2D_DESC description{};
		if (auto* picture = game::TextureOf(effect.Picture()))
			picture->GetDesc(&description);
		const bool                 banded = description.Height <= kTallestBand;
		const bool                 dissolves = banded && effect.DissolvesByPalette();
		const TextureBaker::Lookup lookup{ .row = effect.PaletteRow(dissolves ? particleRed : 1.0f), .bands = banded ? kBands : 1,
			.color = effect.Has(Flag::kGrayscaleToPaletteColor), .opacity = effect.DissolvesByPalette(), .bandsByOpacity = dissolves };
		return { ImportThroughPalette(effect, lookup), banded ? kBands : 0, dissolves };
	}

	TextureRef MaterialLibrary::ImportPainted(std::uint64_t key, TextureUse use, std::uint32_t maxSize, Sources sources, Painter paint)
	{
		const auto painted = paint();
		auto       imported = painted ? runtime_.ImportTexture(painted.Get(), key, use, maxSize) : nullptr;
		if (!imported)
			return nullptr;
		textures_[key] = imported;
		sources_[key] = sources;
		fresh_.push_back({ imported, use, maxSize, frame_, std::move(sources), std::move(paint) });
		return imported;
	}

	void MaterialLibrary::ReportPainting(ID3D11Texture2D& painted, const Fresh& fresh)
	{
		const auto* picture = fresh.sources.front().get();
		auto*       source = game::ViewOf(picture);
		const auto  copy = source ? baker_.BakePalette(*source, *source, {}) : nullptr;
		const auto after = baker_.SmallestTexel(painted);
		const auto before = copy ? baker_.SmallestTexel(*copy.Get()) : TextureBaker::Texel{};
		log::debug("painted {} of '{}' at {}: smallest level ({}, {}, {}, {}) from ({}, {}, {}, {})",
			fresh.use == TextureUse::kColor ? "colours" : fresh.use == TextureUse::kNormal ? "relief" : "values", game::NameOf(picture), static_cast<const void*>(source),
			after[0], after[1], after[2], after[3], before[0], before[1], before[2], before[3]);
	}

	bool MaterialLibrary::IsSnowyTree(const RE::BSLightingShaderProperty& property)
	{
		if (!IsLeaf(property) || !property.flags.any(Flag::kTreeAnim))
			return false;
		const auto& picture = static_cast<const RE::BSLightingShaderMaterialBase*>(property.material)->diffuseTexture;
		auto*       view = game::ViewOf(picture.get());
		if (!view)
			return false;
		auto& branches = branches_.try_emplace(picture.get(), Branches{ picture, frame_ }).first->second;
		if (!branches.gain && frame_ - branches.firstSeen >= kFramesToFill) {
			const auto mean = MeanOfSolid(baker_.Thumbnail(*view));
			branches.gain = GainOfSnow(mean);
			log::debug("branches of '{}': mean colour ({:.0f}, {:.0f}, {:.0f}), gain {:.2f}, {}", game::NameOf(picture.get()), mean.x, mean.y, mean.z, *branches.gain,
				property.flags.any(Flag::kSkinned) ? "a tree with bones" : "without bones");
		}
		return branches.gain.value_or(1.0f) > 1.0f;
	}

	void MaterialLibrary::PaintAgain()
	{
		constexpr int           kMostPerFrame = 4;
		++frame_;
		for (int i = 0; i < kMostPerFrame && !fresh_.empty() && frame_ - fresh_.front().paintedAt >= kFramesToFill; ++i) {
			const auto fresh = std::move(fresh_.front());
			fresh_.pop_front();
			const auto texture = fresh.texture.lock();
			const auto painted = texture ? fresh.paint() : nullptr;
			if (!painted)
				continue;
			runtime_.ReplacePicture(*texture, painted.Get(), fresh.use, fresh.maxSize);
			if (settings_.verboseLog)
				ReportPainting(*painted.Get(), fresh);
		}
	}

	void MaterialLibrary::ForgetUnused()
	{
		std::erase_if(branches_, [](const auto& entry) { return entry.second.picture->GetRefCount() == 1; });
		std::erase_if(materials_, [](const auto& entry) { return entry.second.expired(); });
		std::erase_if(textures_, [](const auto& entry) { return entry.second.expired(); });
		std::erase_if(sources_, [this](const auto& entry) { return !textures_.contains(entry.first); });
	}
}
