#pragma once

#include "core/effect.h"

#include "game_headers.h"

#include <cstdint>
#include <optional>

namespace magnus
{
	// What the game's effect shader draws, read from its property: flames, embers, falling water.
	class EffectSource
	{
	public:
		using Flag = RE::BSShaderProperty::EShaderPropertyFlag;

		explicit EffectSource(const RE::BSEffectShaderProperty& property);

		const RE::NiSourceTexture* Picture() const { return material_.sourceTexture.get(); }
		// Null unless the picture is a mask for a palette.
		const RE::NiSourceTexture* Palette() const;

		bool Has(Flag flag) const { return property_.flags.any(flag); }
		// Whether the palette says how the picture dissolves as the effect fades.
		bool DissolvesByPalette() const { return Palette() && Has(Flag::kGrayscaleToPaletteAlpha); }
		bool ClampsU() const;
		bool ClampsV() const;

		// 1 follows the scene's light entirely, 0 shines on its own.
		float LitShare() const;
		// How bright it shines in linear light, 1 being white on screen.
		float Brightness() const;
		float PaletteRow(float vertexRed) const;
		// The effect's own share of the palette row.
		float PaletteRed() const;
		// Over how many units it fades out in front of a surface, if the game says so.
		std::optional<float> SoftDistance() const;
		// The state of this moment. The material holds the power of two of the brightness, the tint the rest.
		EffectState Now() const;

		// Changes when the material has to be made again, not with a flicker or a fade.
		std::uint64_t Identity() const;

	private:
		const RE::BSEffectShaderProperty& property_;
		const RE::BSEffectShaderMaterial& material_;
	};

	// Null for other shaders and for effects without a material.
	const RE::BSEffectShaderProperty* EffectPropertyOf(const RE::BSGeometry& geometry);
}
