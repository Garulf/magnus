#pragma once

#include "core/geometry.h"

#include "game_headers.h"

#include <d3d11.h>

namespace magnus::game
{
	inline Vec3 ToVec3(const RE::NiPoint3& p) { return { p.x, p.y, p.z }; }
	inline Vec3 ToVec3(const RE::NiColor& c) { return { c.red, c.green, c.blue }; }

	inline GameTransform ToGameTransform(const RE::NiTransform& transform)
	{
		GameTransform out;
		for (int r = 0; r < 3; ++r) {
			for (int c = 0; c < 3; ++c)
				out.rotation[r][c] = transform.rotate.entry[r][c];
		}
		out.translation = ToVec3(transform.translate);
		out.scale = transform.scale;
		return out;
	}

	// CommonLib declares D3D11 types of its own; these are the same COM objects.
	inline ID3D11Texture2D* TextureOf(const RE::NiSourceTexture* texture)
	{
		return texture && texture->rendererTexture ? reinterpret_cast<ID3D11Texture2D*>(texture->rendererTexture->texture) : nullptr;
	}

	inline ID3D11ShaderResourceView* ViewOf(const RE::NiSourceTexture* texture)
	{
		return texture && texture->rendererTexture ? reinterpret_cast<ID3D11ShaderResourceView*>(texture->rendererTexture->resourceView) : nullptr;
	}

	inline const char* NameOf(const RE::NiSourceTexture* texture)
	{
		const char* name = texture ? texture->name.c_str() : nullptr;
		return name ? name : "";
	}

	inline bool IsHidden(const RE::NiAVObject& object)
	{
		return object.GetFlags().any(RE::NiAVObject::Flag::kHidden);
	}

	inline RE::ShadowSceneNode* WorldScene()
	{
		return RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
	}
}
