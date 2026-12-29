#include "scene/copies.h"

#include "core/hash.h"
#include "log.h"
#include "scene/game.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace magnus
{
	namespace
	{
		using Flag = RE::BSShaderProperty::EShaderPropertyFlag;

		constexpr std::uint64_t kForgetAfterFrames = 300;
		constexpr float         kUsualDistance = 7000.0f;
		// Groups stay a little longer than they take to appear, so that standing at the edge does not make them blink.
		constexpr float kKeepShare = 1.1f;

		float DistanceTo(const RE::BSMultiBoundAABB& box, Vec3 eye)
		{
			const Vec3 away = game::ToVec3(box.center) - eye;
			const Vec3 outside{ std::max(std::abs(away.x) - box.size.x, 0.0f), std::max(std::abs(away.y) - box.size.y, 0.0f),
				std::max(std::abs(away.z) - box.size.z, 0.0f) };
			return std::sqrt(Dot(outside, outside));
		}

		float ReachOf(float renderDistance)
		{
			return std::isfinite(renderDistance) && renderDistance > 0.0f ? renderDistance : kUsualDistance;
		}

		// The game keeps its own copy of what it gave to the graphics card. Only the low half of its size is set.
		std::span<const std::uint16_t> HalvesOf(const RE::BSMultiStreamInstanceTriShape::InstanceGroup& group)
		{
			const auto& buffer = *group.vertexBuffer;
			if (!buffer.m_data)
				return {};
			return { static_cast<const std::uint16_t*>(buffer.m_data), static_cast<std::uint32_t>(buffer.byteWidth) / sizeof(std::uint16_t) };
		}

		InstanceLook LookOf(const RE::BSMultiStreamInstanceTriShape& shape, const RE::BSShaderProperty& property)
		{
			InstanceLook look;
			if (const auto* alpha = shape.GetGeometryRuntimeData().alphaProperty.get())
				look.alpha = DecodeAlpha(alpha->alphaFlags, alpha->alphaThreshold);
			// Blades and trees are cut out of their texture. Blending would only soften their edges, for many more rays.
			look.alpha.blend = false;
			look.alpha.source = AlphaState{}.source;
			look.alpha.destination = AlphaState{}.destination;
			look.doubleSided = property.flags.any(Flag::kTwoSided);
			look.vertexColors = true;
			return look;
		}
	}

	std::optional<CopiedThing> CopiedThingOf(const RE::BSGeometry& geometry)
	{
		static const REL::Relocation<const RE::NiRTTI*> grass{ RE::NiRTTI_BSGrassShaderProperty };
		static const REL::Relocation<const RE::NiRTTI*> tree{ RE::NiRTTI_BSDistantTreeShaderProperty };
		const auto* property = geometry.GetGeometryRuntimeData().shaderProperty.get();
		const auto* type = property ? property->GetRTTI() : nullptr;
		if (type == grass.get())
			return CopiedThing::kGrass;
		return type == tree.get() ? std::optional(CopiedThing::kDistantTree) : std::nullopt;
	}

	CopiesTracker::CopiesTracker(Runtime& runtime, const Settings& settings, MaterialLibrary& materials) :
		runtime_(runtime), settings_(settings), materials_(materials)
	{}

	CopiesTracker::~CopiesTracker()
	{
		Clear();
	}

	void CopiesTracker::Clear()
	{
		for (const auto& [buffer, placed] : groups_) {
			if (placed.retained)
				runtime_.DestroyRetained(placed.retained);
		}
		groups_.clear();
		meshes_.clear();
	}

	void CopiesTracker::BeginFrame()
	{
		++frame_;
	}

	MeshRef CopiesTracker::MeshOf(RE::BSMultiStreamInstanceTriShape& shape, RE::BSShaderProperty& property)
	{
		const auto* buffers = shape.GetGeometryRuntimeData().rendererData;
		if (!buffers || !buffers->rawVertexData || !buffers->rawIndexData)
			return nullptr;
		const auto material = materials_.ForCopies(property.GetBaseTexture());
		const auto& counts = shape.GetTrishapeRuntimeData();
		const auto  source = MixHash(HashText("copies"), reinterpret_cast<std::uintptr_t>(buffers->vertexBuffer));
		const auto  sized = MixHash(source, (std::uint64_t{ counts.vertexCount } << 32) | counts.triangleCount);
		const auto  key = MixHash(sized, reinterpret_cast<std::uintptr_t>(material.get()));
		auto&       entry = meshes_[key];
		if (auto shared = entry.lock())
			return shared;

		auto mesh = DecodeVertices(reinterpret_cast<const std::byte*>(buffers->rawVertexData), counts.vertexCount,
			std::bit_cast<std::uint64_t>(buffers->vertexDesc), { .vertexAlpha = false });
		// Flat blades and trees take the light of the ground they stand on, or every second one would be dark.
		if (property.flags.any(Flag::kTwoSided)) {
			for (auto& vertex : mesh.vertices) {
				vertex.normal[0] = vertex.normal[1] = 0.0f;
				vertex.normal[2] = 1.0f;
			}
		}
		Surface surface{ {}, material };
		AppendTriangles({ buffers->rawIndexData, std::size_t{ counts.triangleCount } * 3 }, mesh.vertices.size(), surface.indices);
		if (surface.indices.empty())
			return nullptr;
		FillMissingNormals(mesh.vertices, surface.indices);
		auto created = runtime_.CreateMesh(key, mesh, { &surface, 1 });
		entry = created;
		return created;
	}

	void CopiesTracker::Place(Placed& placed, const Group& group, RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing)
	{
		auto&       property = *shape.GetGeometryRuntimeData().shaderProperty;
		const auto  halves = HalvesOf(group);
		const auto  stride = halves.size() / group.instanceCount;
		const auto  copies = thing == CopiedThing::kGrass ? DecodeTufts(halves, stride, property.flags.any(Flag::kUniformScale)) :
		                                                        DecodeDistantTrees(halves, stride);
		const auto  world = game::ToGameTransform(shape.world);
		const char* name = shape.name.c_str();
		if (settings_.verboseLog) {
			const auto at = copies.empty() ? Vec3{} : world.Apply(copies.front().Apply({}));
			log::debug("{} '{}': {} of {} copies, {} halves each, first at ({:.0f}, {:.0f}, {:.0f}), box ({:.0f}, {:.0f}, {:.0f}) by ({:.0f}, {:.0f}, {:.0f}), seen from {:.0f}",
				thing == CopiedThing::kGrass ? "grass" : "distant tree", name ? name : "", copies.size(), group.instanceCount, stride,
				at.x, at.y, at.z, group.center.x, group.center.y, group.center.z, group.size.x, group.size.y, group.size.z,
				shape.GetMultiStreamTrishapeRuntimeData().renderDistance);
		}
		if (copies.empty())
			return;
		placed.mesh = MeshOf(shape, property);
		if (!placed.mesh)
			return;
		placed.retained = runtime_.CreateRetained(*placed.mesh, ToTraced(world), LookOf(shape, property), copies);
		placed.visible = placed.retained != 0;
	}

	void CopiesTracker::Track(RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing, Vec3 eye, WorkBudget<>& budget)
	{
		auto& property = *shape.GetGeometryRuntimeData().shaderProperty;
		const bool loaded = game::TextureOf(property.GetBaseTexture()) != nullptr;
		const auto& data = shape.GetMultiStreamTrishapeRuntimeData();
		const float reach = thing == CopiedThing::kDistantTree ? std::numeric_limits<float>::infinity() : ReachOf(data.renderDistance);
		for (const auto* group : data.instanceGroups) {
			auto* buffer = group && group->vertexBuffer ? reinterpret_cast<ID3D11Buffer*>(group->vertexBuffer->buffer) : nullptr;
			if (!buffer || group->instanceCount == 0)
				continue;
			auto       found = groups_.find(buffer);
			const bool known = found != groups_.end();
			if (DistanceTo(*group, eye) > (known ? reach * kKeepShare : reach))
				continue;
			if (!known) {
				if (!loaded || !budget.Left())
					continue;
				found = groups_.try_emplace(buffer).first;
				found->second.source = buffer;
				budget.Spend([&] { Place(found->second, *group, shape, thing); });
			}
			auto& placed = found->second;
			placed.lastSeen = frame_;
			if (placed.retained && !placed.visible) {
				runtime_.ShowRetained(placed.retained, true);
				placed.visible = true;
			}
		}
	}

	void CopiesTracker::HideUnseen()
	{
		for (auto it = groups_.begin(); it != groups_.end();) {
			auto& placed = it->second;
			if (placed.lastSeen != frame_ && placed.visible) {
				runtime_.ShowRetained(placed.retained, false);
				placed.visible = false;
			}
			if (frame_ - placed.lastSeen <= kForgetAfterFrames) {
				++it;
				continue;
			}
			if (placed.retained)
				runtime_.DestroyRetained(placed.retained);
			it = groups_.erase(it);
		}
		std::erase_if(meshes_, [](const auto& mesh) { return mesh.second.expired(); });
	}
}
