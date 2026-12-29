#pragma once

#include "remix/runtime.h"

namespace magnus
{
	struct ImportFormat
	{
		DXGI_FORMAT   format{ DXGI_FORMAT_UNKNOWN };
		std::uint32_t encoding{ REMIXAPI_TEXTURE_ENCODING_NONE };
	};

	// The format the runtime reads a game texture as, or unknown when it cannot use it.
	inline ImportFormat ChooseImportFormat(DXGI_FORMAT source, TextureUse use)
	{
		const auto encoding = use == TextureUse::kNormal ? REMIXAPI_TEXTURE_ENCODING_NORMAL_TANGENT_XY : REMIXAPI_TEXTURE_ENCODING_NONE;
		switch (source) {
		case DXGI_FORMAT_BC1_TYPELESS:
		case DXGI_FORMAT_BC1_UNORM:
		case DXGI_FORMAT_BC1_UNORM_SRGB:
			return { DXGI_FORMAT_BC1_UNORM, encoding };
		case DXGI_FORMAT_BC2_TYPELESS:
		case DXGI_FORMAT_BC2_UNORM:
		case DXGI_FORMAT_BC2_UNORM_SRGB:
			return { DXGI_FORMAT_BC2_UNORM, encoding };
		case DXGI_FORMAT_BC3_TYPELESS:
		case DXGI_FORMAT_BC3_UNORM:
		case DXGI_FORMAT_BC3_UNORM_SRGB:
			return { DXGI_FORMAT_BC3_UNORM, encoding };
		case DXGI_FORMAT_BC7_TYPELESS:
		case DXGI_FORMAT_BC7_UNORM:
		case DXGI_FORMAT_BC7_UNORM_SRGB:
			return { DXGI_FORMAT_BC7_UNORM, encoding };
		case DXGI_FORMAT_R8G8B8A8_TYPELESS:
		case DXGI_FORMAT_R8G8B8A8_UNORM:
		case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
			return { DXGI_FORMAT_R8G8B8A8_UNORM, encoding };
		case DXGI_FORMAT_B8G8R8A8_TYPELESS:
		case DXGI_FORMAT_B8G8R8A8_UNORM:
		case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
			return { DXGI_FORMAT_B8G8R8A8_UNORM, encoding };
		case DXGI_FORMAT_BC5_TYPELESS:
		case DXGI_FORMAT_BC5_UNORM:
			if (use == TextureUse::kNormal)
				return { DXGI_FORMAT_BC5_UNORM, encoding };
			return {};
		case DXGI_FORMAT_R8_UNORM:
			if (use == TextureUse::kValues)
				return { DXGI_FORMAT_R8_UNORM, encoding };
			return {};
		default:
			return {};
		}
	}
}
