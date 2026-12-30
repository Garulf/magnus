#pragma once

#include "core/copies.h"
#include "core/settings.h"
#include "core/wind.h"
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
#include <vector>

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
		// How bright grass is beside other things in this light, for red, green and blue.
		void ShadeGrass(Vec3 share);
		void Clear();

	private:
		using Group = RE::BSMultiStreamInstanceTriShape::InstanceGroup;

		// The copies of a group that share a brightness.
		struct Stand
		{
			Runtime::RetainedHandle retained{ 0 };
			float                   brightness{ 1.0f };
			std::vector<Affine>     copies;
		};

		struct Placed
		{
			// Keeps the address from standing for another buffer.
			Microsoft::WRL::ComPtr<ID3D11Buffer> source;
			MeshRef                              mesh;
			std::vector<Stand>                   stands;
			std::uint64_t                        lastSeen{ 0 };
			bool                                 visible{ false };
			Vec3                                 tint{ 1.0f, 1.0f, 1.0f };

			bool                leans{ false };
			BladeBend           bend;
			float               wavePeriod{ 0.0f };
			float               windTime{ 0.0f };
			bool                leaning{ false };
		};

		struct Tuft
		{
			MeshRef   mesh;
			BladeBend bend;
		};
		struct KnownTuft
		{
			std::weak_ptr<Mesh> mesh;
			BladeBend           bend;
		};

		Tuft    TuftOf(RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing);
		void    Show(Placed& placed, bool visible);
		void    Remove(Placed& placed);
		void    Place(Placed& placed, const Group& group, RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing);
		// Whether the group was described anew, with its present tint.
		bool    Lean(Placed& placed, const RE::BSMultiStreamInstanceTriShape& shape, float distance);
		void    Restyle(const Placed& placed, const RE::BSMultiStreamInstanceTriShape& shape);

		Runtime&                                               runtime_;
		const Settings&                                        settings_;
		MaterialLibrary&                                       materials_;
		std::unordered_map<ID3D11Buffer*, Placed>              groups_;
		std::unordered_map<std::uint64_t, KnownTuft>           tufts_;
		std::uint64_t                                          frame_{ 0 };
		Vec3                                                   grassTint_{ 1.0f, 1.0f, 1.0f };
		float                                                  windStrength_{ 0.0f };
		float                                                  windTimer_{ 0.0f };
	};
}
