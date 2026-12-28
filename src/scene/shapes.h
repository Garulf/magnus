#pragma once

#include "core/settings.h"
#include "remix/runtime.h"
#include "scene/materials.h"

#include "game_headers.h"

#include <chrono>
#include <optional>
#include <unordered_map>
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

		// Walks the scene below root, leaving out one branch.
		void Update(RE::NiAVObject& root, const RE::NiAVObject* excluded);
		// Draws the characters of the last update, relative to the origin.
		void DrawSkinned(Vec3 origin);
		void Clear();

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

		struct Entry
		{
			RE::NiPointer<RE::BSTriShape> shape;
			std::uint64_t                 identity{ 0 };
			std::uint64_t                 lastSeen{ 0 };
			MeshRef                       mesh;
			InstanceLook                  look;
			bool                          skinned{ false };
			std::unique_ptr<LiveFace>     face;
			Runtime::RetainedHandle       retained{ 0 };
			Affine                        transform{};
			bool                          visible{ false };
		};

		using Clock = std::chrono::steady_clock;

		void Visit(RE::NiAVObject& object, const RE::NiAVObject* excluded);
		void Track(RE::BSTriShape& shape, RE::BSLightingShaderProperty& property);
		void Build(Entry& entry, RE::BSLightingShaderProperty& property);
		void Release(Entry& entry);
		void Place(Entry& entry);
		void RefreshFace(Entry& entry);
		void HideAndForget();
		bool BudgetLeft() const;

		std::vector<Surface> SplitSurfaces(const RE::BSLightingShaderProperty& property, const DecodedMesh& mesh,
			std::vector<std::uint32_t> indices);
		MeshRef              ShareMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces);

		Runtime&                                              runtime_;
		const Settings&                                       settings_;
		MaterialLibrary                                       materials_;
		std::unordered_map<const RE::BSTriShape*, Entry>      shapes_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Mesh>> meshes_;
		std::vector<Entry*>                                   skinnedNow_;
		std::vector<Affine>                                   pose_;
		std::uint64_t                                         frame_{ 0 };
		std::uint64_t                                         nextUniqueMesh_{ 1 };
		Clock::time_point                                     deadline_{};
	};
}
