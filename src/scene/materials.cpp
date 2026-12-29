#include "scene/materials.h"

#include "core/hash.h"
#include "log.h"
#include "scene/game.h"

#include <algorithm>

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

		const char* name = texture->name.c_str();
		const auto  hash = MixHash(HashText(name ? name : ""), key);
		auto        imported = runtime_.ImportTexture(source, hash, use, static_cast<std::uint32_t>(settings_.maxTextureSize));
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
		description.albedo = Import(material.diffuseTexture.get(), TextureUse::kColor);
		if (!property.flags.any(Flag::kModelSpaceNormals))
			description.normal = Import(material.normalTexture.get(), TextureUse::kNormal);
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

	MaterialRef MaterialLibrary::ForTerrainLayer(const RE::BSLightingShaderMaterialLandscape& material, std::size_t layer)
	{
		const auto* diffuse = layer == 0 ? material.diffuseTexture.get() : material.landscapeDiffuseTexture[layer - 1].get();
		const auto* normal = layer == 0 ? material.normalTexture.get() : material.landscapeNormalTexture[layer - 1].get();

		MaterialDescription description;
		description.roughness = settings_.roughness;
		description.albedo = Import(diffuse, TextureUse::kColor);
		description.normal = Import(normal, TextureUse::kNormal);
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

	void MaterialLibrary::ForgetUnused()
	{
		std::erase_if(materials_, [](const auto& entry) { return entry.second.expired(); });
		std::erase_if(textures_, [](const auto& entry) { return entry.second.expired(); });
	}
}
