#include "scene/effects.h"

#include "core/color.h"
#include "core/hash.h"
#include "scene/game.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kRowSteps = 16.0f;
		constexpr float kFullInfluence = 255.0f;

		// Names of the address modes say which axis repeats.
		bool RepeatsU(RE::BSGraphics::TextureAddressMode mode)
		{
			return mode == RE::BSGraphics::TextureAddressMode::kWrapSClampT || mode == RE::BSGraphics::TextureAddressMode::kWrapSWrapT;
		}

		bool RepeatsV(RE::BSGraphics::TextureAddressMode mode)
		{
			return mode == RE::BSGraphics::TextureAddressMode::kClampSWrapT || mode == RE::BSGraphics::TextureAddressMode::kWrapSWrapT;
		}

		float Finite(float value, float otherwise)
		{
			return std::isfinite(value) ? value : otherwise;
		}

		const RE::BSEffectShaderMaterial& MaterialOf(const RE::BSEffectShaderProperty& property)
		{
			return *static_cast<const RE::BSEffectShaderMaterial*>(property.material);
		}
	}

	const RE::BSEffectShaderProperty* EffectPropertyOf(const RE::BSGeometry& geometry)
	{
		static const REL::Relocation<const RE::NiRTTI*> effect{ RE::NiRTTI_BSEffectShaderProperty };
		const auto* property = geometry.GetGeometryRuntimeData().shaderProperty.get();
		return property && property->GetRTTI() == effect.get() && property->material ?
		           static_cast<const RE::BSEffectShaderProperty*>(property) :
		           nullptr;
	}

	EffectSource::EffectSource(const RE::BSEffectShaderProperty& property) :
		property_(property), material_(MaterialOf(property))
	{}

	const RE::NiSourceTexture* EffectSource::Palette() const
	{
		return Has(Flag::kGrayscaleToPaletteColor) || Has(Flag::kGrayscaleToPaletteAlpha) ? material_.greyscaleTexture.get() : nullptr;
	}

	bool EffectSource::ClampsU() const { return !RepeatsU(material_.effectClampMode.get()); }
	bool EffectSource::ClampsV() const { return !RepeatsV(material_.effectClampMode.get()); }

	float EffectSource::LitShare() const
	{
		return Has(Flag::kEffectLighting) ? static_cast<float>(material_.unk81) / kFullInfluence : 0.0f;
	}

	float EffectSource::Brightness() const
	{
		return Has(Flag::kGrayscaleToPaletteColor) ? ToLinear({ Finite(material_.baseColorScale, 1.0f), 0.0f, 0.0f }).x : 1.0f;
	}

	float EffectSource::PaletteRow(float vertexRed) const
	{
		return std::clamp(std::round(PaletteRed() * vertexRed * kRowSteps) / kRowSteps, 0.0f, 1.0f);
	}

	float EffectSource::PaletteRed() const
	{
		return Finite(material_.baseColor.red, 1.0f);
	}

	std::optional<float> EffectSource::SoftDistance() const
	{
		const float depth = material_.softFalloffDepth;
		return Has(Flag::kSoftEffect) && std::isfinite(depth) && depth > 0.0f ? std::optional(depth) : std::nullopt;
	}

	EffectState EffectSource::Now() const
	{
		const auto& color = material_.baseColor;
		const float brightness = SplitBrightness(Brightness()).tint;
		const auto  moment = RE::BSShaderManager::State::GetSingleton().textureTransformCurrentBuffer & 1;
		const auto& offset = material_.texCoordOffset[moment];
		const auto& scale = material_.texCoordScale[moment];

		EffectState state;
		state.tint = Has(Flag::kGrayscaleToPaletteColor) ?
		                 Vec3{ brightness, brightness, brightness } :
		                 Vec3{ Finite(color.red, 1.0f), Finite(color.green, 1.0f), Finite(color.blue, 1.0f) };
		state.opacity = std::clamp(Finite(color.alpha, 1.0f) * Finite(property_.alpha, 1.0f), 0.0f, 1.0f);
		state.textureOffset = { Finite(offset.x, 0.0f), Finite(offset.y, 0.0f) };
		state.textureScale = { Finite(scale.x, 1.0f), Finite(scale.y, 1.0f) };
		if (Has(Flag::kFalloff)) {
			state.falloff = Falloff{ Finite(material_.falloffStartAngle, 1.0f), Finite(material_.falloffStopAngle, 0.0f),
				Finite(material_.falloffStartOpacity, 1.0f), Finite(material_.falloffStopOpacity, 1.0f) };
		}
		return state;
	}

	std::uint64_t EffectSource::Identity() const
	{
		auto hash = MixHash(kHashSeed, reinterpret_cast<std::uintptr_t>(game::TextureOf(Picture())));
		if (Has(Flag::kGrayscaleToPaletteColor))
			hash = MixHash(hash, std::bit_cast<std::uint32_t>(PaletteRow(1.0f)));
		hash = MixHash(hash, reinterpret_cast<std::uintptr_t>(game::TextureOf(Palette())));
		hash = MixHash(hash, std::bit_cast<std::uint32_t>(SplitBrightness(Brightness()).intensity));
		return MixHash(hash, property_.flags.underlying());
	}
}
