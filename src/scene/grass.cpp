#include "scene/grass.h"

#include "core/hash.h"
#include "log.h"
#include "scene/game.h"
#include "scene/index_readback.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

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

		InstanceLook LookOf(const RE::BSMultiStreamInstanceTriShape& shape, const RE::BSGrassShaderProperty& property)
		{
			InstanceLook look;
			if (const auto* alpha = shape.GetGeometryRuntimeData().alphaProperty.get())
				look.alpha = DecodeAlpha(alpha->alphaFlags, alpha->alphaThreshold);
			// Blades are cut out of their texture. Blending would only soften their edges, for many more rays.
			look.alpha.blend = false;
			look.alpha.source = AlphaState{}.source;
			look.alpha.destination = AlphaState{}.destination;
			look.doubleSided = property.flags.any(Flag::kTwoSided);
			look.vertexColors = true;
			return look;
		}
	}

	RE::BSGrassShaderProperty* GrassPropertyOf(const RE::BSGeometry& geometry)
	{
		static const REL::Relocation<const RE::NiRTTI*> grass{ RE::NiRTTI_BSGrassShaderProperty };
		auto* property = geometry.GetGeometryRuntimeData().shaderProperty.get();
		return property && property->GetRTTI() == grass.get() ? static_cast<RE::BSGrassShaderProperty*>(property) : nullptr;
	}

	GrassTracker::GrassTracker(Runtime& runtime, const Settings& settings, MaterialLibrary& materials) :
		runtime_(runtime), settings_(settings), materials_(materials)
	{}

	GrassTracker::~GrassTracker()
	{
		Clear();
	}

	void GrassTracker::Clear()
	{
		for (const auto& [buffer, placed] : groups_) {
			if (placed.retained)
				runtime_.DestroyRetained(placed.retained);
		}
		groups_.clear();
		meshes_.clear();
	}

	void GrassTracker::BeginFrame()
	{
		++frame_;
	}

	MeshRef GrassTracker::MeshOf(RE::BSMultiStreamInstanceTriShape& shape, RE::BSGrassShaderProperty& property)
	{
		const auto* buffers = shape.GetGeometryRuntimeData().rendererData;
		if (!buffers || !buffers->rawVertexData || !buffers->rawIndexData)
			return nullptr;
		const auto material = materials_.ForGrass(property.GetBaseTexture());
		const auto& counts = shape.GetTrishapeRuntimeData();
		const auto  source = MixHash(HashText("grass"), reinterpret_cast<std::uintptr_t>(buffers->vertexBuffer));
		const auto  sized = MixHash(source, (std::uint64_t{ counts.vertexCount } << 32) | counts.triangleCount);
		const auto  key = MixHash(sized, reinterpret_cast<std::uintptr_t>(material.get()));
		auto&       entry = meshes_[key];
		if (auto shared = entry.lock())
			return shared;

		auto mesh = DecodeVertices(reinterpret_cast<const std::byte*>(buffers->rawVertexData), counts.vertexCount,
			std::bit_cast<std::uint64_t>(buffers->vertexDesc), { .vertexAlpha = false });
		// Blades take the light of the ground they stand on, or every second one would be dark.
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

	void GrassTracker::Place(Placed& placed, const Group& group, RE::BSMultiStreamInstanceTriShape& shape, RE::BSGrassShaderProperty& property)
	{
		const auto halves = DownloadShorts(*placed.source.Get());
		const auto used = std::min(halves.size(), std::size_t{ group.instanceCount } * kHalvesPerTuft);
		const auto tufts = DecodeTufts(std::span(halves).first(used), property.flags.any(Flag::kUniformScale));
		const auto world = game::ToGameTransform(shape.world);
		const bool fits = TuftsFillBox(tufts, world, game::ToVec3(group.center), game::ToVec3(group.size));
		if (settings_.verboseLog) {
			const auto& first = tufts.empty() ? Affine{} : tufts.front();
			log::debug("grass '{}': {} of {} tufts, {} halves, instance size {}, first at ({:.0f}, {:.0f}, {:.0f}), shape at ({:.0f}, {:.0f}, {:.0f}), box ({:.0f}, {:.0f}, {:.0f}) by ({:.0f}, {:.0f}, {:.0f}), {}",
				shape.name.c_str() ? shape.name.c_str() : "", tufts.size(), group.instanceCount, halves.size(),
				shape.GetMultiStreamTrishapeRuntimeData().instanceSize, first.m[0][3], first.m[1][3], first.m[2][3],
				world.translation.x, world.translation.y, world.translation.z, group.center.x, group.center.y, group.center.z,
				group.size.x, group.size.y, group.size.z, fits ? "shown" : "NOT in its box");
		}
		if (!fits)
			return;
		placed.mesh = MeshOf(shape, property);
		if (!placed.mesh)
			return;
		placed.retained = runtime_.CreateRetained(*placed.mesh, ToTraced(world), LookOf(shape, property), tufts);
		placed.visible = placed.retained != 0;
	}

	void GrassTracker::Track(RE::BSMultiStreamInstanceTriShape& shape, RE::BSGrassShaderProperty& property, Vec3 eye, bool mayAdd)
	{
		const auto& data = shape.GetMultiStreamTrishapeRuntimeData();
		const float reach = std::isfinite(data.renderDistance) && data.renderDistance > 0.0f ? data.renderDistance : kUsualDistance;
		mayAdd = mayAdd && game::TextureOf(property.GetBaseTexture());
		for (const auto* group : data.instanceGroups) {
			auto* buffer = group && group->vertexBuffer ? reinterpret_cast<ID3D11Buffer*>(group->vertexBuffer->buffer) : nullptr;
			if (!buffer || group->instanceCount == 0)
				continue;
			auto       found = groups_.find(buffer);
			const bool known = found != groups_.end();
			if (DistanceTo(*group, eye) > (known ? reach * kKeepShare : reach))
				continue;
			if (!known) {
				if (!std::exchange(mayAdd, false))
					continue;
				found = groups_.try_emplace(buffer).first;
				found->second.source = buffer;
				Place(found->second, *group, shape, property);
			}
			auto& placed = found->second;
			placed.lastSeen = frame_;
			if (placed.retained && !placed.visible) {
				runtime_.ShowRetained(placed.retained, true);
				placed.visible = true;
			}
		}
	}

	void GrassTracker::HideUnseen()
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
