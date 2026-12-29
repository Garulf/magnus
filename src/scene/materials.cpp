#include "scene/materials.h"

#include "core/hash.h"
#include "log.h"
#include "scene/game.h"

#include <algorithm>
#include <bit>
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

		float EmissiveStrength(const RE::BSLightingShaderProperty& property)
		{
			if (!property.flags.any(Flag::kOwnEmit) || !property.emissiveColor)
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

	bool IsSkin(const RE::BSShaderMaterial& material)
	{
		const auto feature = material.GetFeature();
		return feature == Feature::kFaceGen || feature == Feature::kFaceGenRGBTint;
	}

	std::uint64_t SkinToneHash(const RE::BSLightingShaderMaterialBase& material)
	{
		if (material.GetFeature() == Feature::kFaceGen) {
			const auto& face = static_cast<const RE::BSLightingShaderMaterialFacegen&>(material);
			return MixHash(reinterpret_cast<std::uintptr_t>(game::TextureOf(face.tintTexture.get())),
				reinterpret_cast<std::uintptr_t>(game::TextureOf(face.detailTexture.get())));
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

	MaterialRef MaterialLibrary::Share(MaterialDescription description)
	{
		auto& entry = materials_[description.Hash()];
		if (auto shared = entry.lock())
			return shared;
		auto created = runtime_.CreateMaterial(std::move(description));
		entry = created;
		return created;
	}

	MaterialRef MaterialLibrary::For(const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material)
	{
		MaterialDescription description;
		description.roughness = settings_.roughness;
		description.albedo = IsSkin(material) ? ImportSkin(material) : Import(material.diffuseTexture.get(), TextureUse::kColor);
		if (!property.flags.any(Flag::kModelSpaceNormals))
			description.normal = Import(material.normalTexture.get(), TextureUse::kNormal);
		description.roughnessMap = ImportRoughness(property, material);
		description.clampU = !(material.textureClampMode & kRepeatU);
		description.clampV = !(material.textureClampMode & kRepeatV);

		if (const float strength = EmissiveStrength(property); strength > 0.0f) {
			const bool glowMap = material.GetFeature() == Feature::kGlowMap;
			description.emissive = glowMap ?
				Import(static_cast<const RE::BSLightingShaderMaterialGlowmap&>(material).glowTexture.get(), TextureUse::kColor) :
				description.albedo;
			description.emissiveIntensity = description.emissive ? strength * settings_.glow : 0.0f;
			log::debug("glow {:.2f} of ({:.2f}, {:.2f}, {:.2f}), glow map {}", property.emissiveMult, property.emissiveColor->red,
				property.emissiveColor->green, property.emissiveColor->blue, glowMap);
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
		description.albedo = ground.albedo;
		description.normal = ground.normal;
		for (const auto layer : layers | std::views::drop(1)) {
			auto covering = ImportGround(material, layer);
			description.coverings.push_back(covering.albedo ? std::move(covering) : ground);
		}
		return Share(std::move(description));
	}

	MaterialRef MaterialLibrary::ForWater(const RE::BSWaterShaderMaterial& material)
	{
		const auto deep = RE::NiColor{ material.deepWaterColor.red, material.deepWaterColor.green, material.deepWaterColor.blue };

		MaterialDescription description;
		description.normal = Import(material.normalTexture1.get(), TextureUse::kNormal);
		description.water = MediumOf(game::ToVec3(material.shallowWaterColor), game::ToVec3(deep), material.aboveWaterFogDistFar);
		return Share(std::move(description));
	}

	TextureRef MaterialLibrary::ImportSkin(const RE::BSLightingShaderMaterialBase& material)
	{
		const auto* plain = material.diffuseTexture.get();
		auto*       skin = game::ViewOf(plain);
		if (!skin)
			return Import(plain, TextureUse::kColor);

		const auto key = MixHash(MixHash(HashText("skin"), reinterpret_cast<std::uintptr_t>(game::TextureOf(plain))), SkinToneHash(material));
		auto&      entry = textures_[key];
		if (auto shared = entry.lock())
			return shared;

		TextureBaker::SkinTone tone;
		if (material.GetFeature() == Feature::kFaceGen) {
			const auto& face = static_cast<const RE::BSLightingShaderMaterialFacegen&>(material);
			tone.paint = game::ViewOf(face.tintTexture.get());
			tone.detail = game::ViewOf(face.detailTexture.get());
		} else {
			tone.tint = game::ToVec3(static_cast<const RE::BSLightingShaderMaterialFacegenTint&>(material).tintColor);
		}
		log::debug("skin '{}': tint ({:.2f}, {:.2f}, {:.2f}), paint {}, detail {}", game::NameOf(plain), tone.tint.x, tone.tint.y, tone.tint.z,
			tone.paint != nullptr, tone.detail != nullptr);
		const auto baked = baker_.BakeSkin(*skin, tone);
		if (!baked)
			return Import(plain, TextureUse::kColor);
		auto imported = runtime_.ImportTexture(baked.Get(), key, TextureUse::kColor, static_cast<std::uint32_t>(settings_.maxTextureSize));
		entry = imported;
		return imported;
	}

	TextureRef MaterialLibrary::ImportRoughness(const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material)
	{
		constexpr std::uint32_t kRed = 0;
		constexpr std::uint32_t kAlpha = 3;
		if (!settings_.gloss || !property.flags.any(Flag::kSpecular) || property.flags.any(Flag::kLODObjects, Flag::kHDLODObjects, Flag::kLODLandscape))
			return nullptr;

		// Skin has its mask in a texture of its own, since its normal maps are of another kind.
		const bool                    separate = property.flags.any(Flag::kModelSpaceNormals);
		const auto*                   picture = separate ? material.specularBackLightingTexture.get() : material.normalTexture.get();
		auto*                         view = game::ViewOf(picture);
		const TextureBaker::GlossMask mask{ separate ? kRed : kAlpha, GlossFrom(material.specularPower, settings_.roughness) };
		if (!view || !mask.range.Varies())
			return nullptr;

		auto key = MixHash(HashText("roughness"), reinterpret_cast<std::uintptr_t>(game::TextureOf(picture)));
		key = MixHash(key, std::uint64_t{ std::bit_cast<std::uint32_t>(mask.range.shiny) } << 2 | mask.channel);
		auto& entry = textures_[key];
		if (auto shared = entry.lock())
			return shared;
		const auto baked = baker_.BakeRoughness(*view, mask);
		if (!baked)
			return nullptr;
		auto imported = runtime_.ImportTexture(baked.Get(), key, TextureUse::kValues, 0);
		entry = imported;
		return imported;
	}

	TextureRef MaterialLibrary::ImportThroughPalette(const EffectSource& effect, float row, std::uint32_t bands)
	{
		auto* mask = game::ViewOf(effect.Picture());
		auto* palette = game::ViewOf(effect.Palette());
		if (!mask || !palette)
			return Import(effect.Picture(), TextureUse::kColor);

		const TextureBaker::Lookup lookup{ row, bands, effect.Has(Flag::kGrayscaleToPaletteColor), effect.Has(Flag::kGrayscaleToPaletteAlpha) };
		auto key = MixHash(HashText(game::NameOf(effect.Picture())), HashText(game::NameOf(effect.Palette())));
		key = MixHash(key, std::bit_cast<std::uint32_t>(row));
		key = MixHash(key, (lookup.color ? 1u : 0u) | (lookup.opacity ? 2u : 0u) | std::uint64_t{ bands } << 2);
		auto& entry = textures_[key];
		if (auto shared = entry.lock())
			return shared;

		const auto baked = baker_.BakePalette(*mask, *palette, lookup);
		if (!baked)
			return Import(effect.Picture(), TextureUse::kColor);
		auto imported = runtime_.ImportTexture(baked.Get(), key, TextureUse::kColor, static_cast<std::uint32_t>(settings_.maxTextureSize));
		entry = imported;
		return imported;
	}

	MaterialRef MaterialLibrary::ForEffect(const EffectSource& effect, float vertexRed)
	{
		const float row = effect.PaletteRow(vertexRed);

		MaterialDescription description;
		description.roughness = settings_.roughness;
		description.albedo = effect.Palette() ? ImportThroughPalette(effect, row, 1) : Import(effect.Picture(), TextureUse::kColor);
		description.litShare = effect.LitShare();
		if (description.litShare < 1.0f) {
			description.emissive = description.albedo;
			description.emissiveIntensity = SplitBrightness(effect.Brightness()).intensity * (1.0f - description.litShare);
		}
		description.clampU = effect.ClampsU();
		description.clampV = effect.ClampsV();
		return Share(std::move(description));
	}

	MaterialRef MaterialLibrary::ForCopies(const RE::NiSourceTexture* picture)
	{
		MaterialDescription description;
		description.roughness = settings_.roughness;
		description.albedo = Import(picture, TextureUse::kColor);
		description.clampU = description.clampV = true;
		return Share(std::move(description));
	}

	ParticlePicture MaterialLibrary::ForParticles(const EffectSource& effect)
	{
		constexpr std::uint32_t kBands = 8;
		constexpr UINT          kTallestBand = 1024;
		if (!effect.Palette())
			return { Import(effect.Picture(), TextureUse::kColor), 0 };

		D3D11_TEXTURE2D_DESC description{};
		if (auto* picture = game::TextureOf(effect.Picture()))
			picture->GetDesc(&description);
		const bool banded = effect.Has(Flag::kGrayscaleToPaletteColor) && description.Height <= kTallestBand;
		return { ImportThroughPalette(effect, effect.PaletteRow(1.0f), banded ? kBands : 1), banded ? kBands : 0 };
	}

	void MaterialLibrary::ForgetUnused()
	{
		std::erase_if(materials_, [](const auto& entry) { return entry.second.expired(); });
		std::erase_if(textures_, [](const auto& entry) { return entry.second.expired(); });
	}
}
