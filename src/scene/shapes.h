#pragma once

#include "core/distant_land.h"
#include "core/settings.h"
#include "core/work_budget.h"
#include "remix/runtime.h"
#include "scene/copies.h"
#include "scene/index_readback.h"
#include "scene/materials.h"
#include "scene/particles.h"
#include "scene/rivers.h"

#include "game_headers.h"

#include <RE/B/BSWaterShaderProperty.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace magnus
{
	// Mirrors the shapes of the game's scene graph into the runtime, frame by frame.
	class ShapeTracker
	{
	public:
		ShapeTracker(Runtime& runtime, const Settings& settings);
		~ShapeTracker();
		ShapeTracker(const ShapeTracker&) = delete;
		ShapeTracker& operator=(const ShapeTracker&) = delete;

		// Walks the scene below the roots, leaving out one branch. Some effects fade by the angle the eye sees them at.
		void Update(std::span<RE::NiAVObject* const> roots, const RE::NiAVObject* excluded, Vec3 eye);
		// Adds the player's hands to the last update. The game keeps them elsewhere: they belong shift away from there.
		void AddHands(RE::NiAVObject& hands, Vec3 shift);
		// Draws the characters and hands of the last update, relative to the origin.
		void DrawMoving(Vec3 origin);
		// Draws the particles of the last update, relative to the origin.
		void DrawParticles(const ViewAxes& view, Vec3 origin);
		void Clear();
		// How bright grass is beside other things in this light, for red, green and blue.
		void ShadeGrass(Vec3 share) { copies_.ShadeGrass(share); }
		// Names from time to time in a verbose log what lies between the eye and the sun.
		void LogSunBlockers(Vec3 towardsSun);

		std::size_t Count() const { return shapes_.size(); }

	private:
		// A face whose vertices the game moves for speech and expressions.
		struct LiveFace
		{
			DecodedMesh          mesh;
			std::vector<Surface> surfaces;
			std::uint64_t        meshHash{ 0 };
			std::uint64_t        positionsHash{ 0 };
		};

		// A mesh whose colours, opacity or texture position the game animates.
		struct LiveMesh
		{
			std::vector<SceneVertex> rest;
			DecodedMesh              mesh;
			std::vector<Surface>     surfaces;
			std::uint64_t            meshHash{ 0 };
			// Spreads the meshes that rest over the frames.
			std::uint64_t            turn{ 0 };
			// The opacity that the picture already has from its palette.
			float                    opacityLine{ 1.0f };
		};

		using GameBuffers = std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, 2>;

		struct Entry
		{
			// Valid only in frames that saw the shape. The buffers keep its address from standing for another one:
			// holding the shape itself would keep it from being cleaned up with the place it belongs to.
			RE::BSTriShape*               shape{ nullptr };
			GameBuffers                   buffers;
			std::uint64_t                 identity{ 0 };
			std::uint64_t                 lastSeen{ 0 };
			MeshRef                       mesh;
			InstanceLook                  look;
			bool                          skinned{ false };
			std::unique_ptr<LiveFace>     face;
			std::unique_ptr<LiveMesh>     effect;
			// Set once the game moved the picture over the shape, as on a waterfall.
			bool                          scrolls{ false };
			std::unique_ptr<LiveMesh>     scrolling;
			Tiling                        tiling;
			Runtime::RetainedHandle       retained{ 0 };
			Affine                        transform{};
			bool                          visible{ false };
			// Whether its vertices carry the weights of leaves in the wind.
			bool                          leafy{ false };
			bool                          fluttering{ false };
			float                         leafStart{ 0.0f };
			// Set for what the player holds in first person.
			std::optional<Vec3>           handsShift;
		};

		struct Particles
		{
			RE::NiParticles* system{ nullptr };
			Vec3             shift{};
		};

		using Clock = std::chrono::steady_clock;

		void Visit(RE::NiAVObject& object, const RE::NiAVObject* excluded);
		void Track(RE::BSTriShape& shape, RE::BSLightingShaderProperty& property);
		void TrackWater(RE::BSTriShape& shape, const RE::BSWaterShaderProperty& property);
		void TrackEffect(RE::BSTriShape& shape, const RE::BSEffectShaderProperty& property);
		void TrackCopies(RE::BSTriShape& shape, CopiedThing thing);
		// The shape's entry, rebuilt when its identity changed. Null when there is no time left or it has no mesh.
		template <class Builder>
		Entry* Refresh(RE::BSTriShape& shape, std::uint64_t identity, bool skinned, Builder&& build);
		void   Build(Entry& entry, RE::BSLightingShaderProperty& property);
		void   BuildWater(Entry& entry, const RE::BSWaterShaderProperty& property);
		void   BuildEffect(Entry& entry, const EffectSource& effect);
		void   Animate(Entry& entry, const EffectSource& effect);
		// Whether the game moves the picture over a shape that was built with it in another place.
		bool   Scrolls(const RE::BSTriShape& shape, const Tiling& now);
		void   Scroll(Entry& entry, const Tiling& now);
		void Release(Entry& entry);
		void AdvanceWind();
		void LetSunPass(Entry& entry, const RE::BSLightingShaderProperty& property);
		void Place(Entry& entry);
		void Flutter(Entry& entry, const RE::BSLightingShaderProperty& property);
		void DrawSkinned(const Entry& entry, Vec3 origin);
		void RefreshFace(Entry& entry);
		void VisitChildren(RE::NiAVObject& object, const RE::NiAVObject* excluded);
		void HideAndForget();
		// Notes once in a verbose log why a shape is missing from the traced picture.
		void Report(RE::BSTriShape& shape, std::string_view reason);
		void ReportGlow(const RE::BSTriShape& shape, const RE::BSLightingShaderProperty& property) const;
		void LogProgress(std::chrono::duration<float, std::milli> walk);

		// Ground keeps the weights of its textures in the mesh's vertex colours.
		MaterialRef MaterialFor(const RE::BSLightingShaderProperty& property, const std::optional<LaidOn>& laidOn, float litShare, DecodedMesh& mesh, std::span<const std::uint32_t> indices);
		MeshRef     ShareMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces);

		Runtime&                                              runtime_;
		const Settings&                                       settings_;
		MaterialLibrary                                       materials_;
		ParticleDrawer                                        particles_;
		CopiesTracker                                         copies_;
		IndexReadback                                         sharedIndices_;
		Rivers                                                rivers_;
		std::uint64_t                                         nextSunReport_{ 0 };
		std::unordered_map<const RE::BSTriShape*, Entry>      shapes_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Mesh>> meshes_;
		std::vector<Entry*>                                   skinnedNow_;
		std::vector<Entry*>                                   handsNow_;
		std::vector<Particles>                                particlesNow_;
		std::optional<Vec3>                                   handsShift_;
		std::vector<Affine>                                   pose_;
		std::unordered_set<const RE::BSTriShape*>             reported_;
		Vec3                                                  eye_{};
		float                                                 shadowDistance_{ 0.0f };
		float                                                 windMagnitude_{ 0.0f };
		std::chrono::duration<float>                          windTime_{};
		Clock::time_point                                     lastUpdate_{ Clock::now() };
		DetailedLand                                          detailed_;
		std::uint64_t                                         frame_{ 0 };
		std::uint64_t                                         nextUniqueMesh_{ 1 };
		WorkBudget<Clock>                                     budget_;
		std::size_t                                           waiting_{ 0 };
		Clock::duration                                       animating_{};
	};
}
