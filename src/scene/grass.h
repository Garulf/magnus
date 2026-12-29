#pragma once

#include "core/grass.h"
#include "core/settings.h"
#include "remix/runtime.h"
#include "scene/materials.h"

#include "game_headers.h"

#include <RE/B/BSGrassShaderProperty.h>
#include <RE/B/BSMultiStreamInstanceTriShape.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <unordered_map>

namespace magnus
{
	// Null for shapes that are not grass.
	RE::BSGrassShaderProperty* GrassPropertyOf(const RE::BSGeometry& geometry);

	// Mirrors the game's grass into the runtime. The game draws one tuft in many places, in groups that come and go
	// with the land around the player.
	class GrassTracker
	{
	public:
		GrassTracker(Runtime& runtime, const Settings& settings, MaterialLibrary& materials);
		~GrassTracker();
		GrassTracker(const GrassTracker&) = delete;
		GrassTracker& operator=(const GrassTracker&) = delete;

		void BeginFrame();
		// Adds at most one new group per call, and only if allowed, since each one is read back from the graphics card.
		void Track(RE::BSMultiStreamInstanceTriShape& shape, RE::BSGrassShaderProperty& property, Vec3 eye, bool mayAdd);
		void HideUnseen();
		void Clear();

	private:
		using Group = RE::BSMultiStreamInstanceTriShape::InstanceGroup;

		struct Placed
		{
			// Keeps the address from standing for another buffer.
			Microsoft::WRL::ComPtr<ID3D11Buffer> source;
			MeshRef                              mesh;
			Runtime::RetainedHandle              retained{ 0 };
			std::uint64_t                        lastSeen{ 0 };
			bool                                 visible{ false };
		};

		MeshRef MeshOf(RE::BSMultiStreamInstanceTriShape& shape, RE::BSGrassShaderProperty& property);
		void    Place(Placed& placed, const Group& group, RE::BSMultiStreamInstanceTriShape& shape, RE::BSGrassShaderProperty& property);

		Runtime&                                               runtime_;
		const Settings&                                        settings_;
		MaterialLibrary&                                       materials_;
		std::unordered_map<ID3D11Buffer*, Placed>              groups_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Mesh>> meshes_;
		std::uint64_t                                          frame_{ 0 };
	};
}
