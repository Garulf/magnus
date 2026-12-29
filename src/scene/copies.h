#pragma once

#include "core/copies.h"
#include "core/settings.h"
#include "core/work_budget.h"
#include "remix/runtime.h"
#include "scene/materials.h"

#include "game_headers.h"

#include <RE/B/BSDistantTreeShaderProperty.h>
#include <RE/B/BSGrassShaderProperty.h>
#include <RE/B/BSMultiStreamInstanceTriShape.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <optional>
#include <unordered_map>

namespace magnus
{
	enum class CopiedThing
	{
		kGrass,
		kDistantTree,
	};

	// Nothing for shapes the game draws only once.
	std::optional<CopiedThing> CopiedThingOf(const RE::BSGeometry& geometry);

	// Mirrors the game's grass and distant trees into the runtime. The game draws one tuft or tree in many places, in
	// groups that come and go with the land around the player.
	class CopiesTracker
	{
	public:
		CopiesTracker(Runtime& runtime, const Settings& settings, MaterialLibrary& materials);
		~CopiesTracker();
		CopiesTracker(const CopiesTracker&) = delete;
		CopiesTracker& operator=(const CopiesTracker&) = delete;

		void BeginFrame();
		void Track(RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing, Vec3 eye, WorkBudget<>& budget);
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

		MeshRef MeshOf(RE::BSMultiStreamInstanceTriShape& shape, RE::BSShaderProperty& property);
		void    Place(Placed& placed, const Group& group, RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing);

		Runtime&                                               runtime_;
		const Settings&                                        settings_;
		MaterialLibrary&                                       materials_;
		std::unordered_map<ID3D11Buffer*, Placed>              groups_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Mesh>> meshes_;
		std::uint64_t                                          frame_{ 0 };
	};
}
