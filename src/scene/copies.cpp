#include "scene/copies.h"

#include "core/hash.h"
#include "core/mesh_decode.h"
#include "log.h"
#include "scene/game.h"

#include <RE/B/BGSDistantTreeBlock.h>
#include <RE/B/BSShaderManager.h>
#include <RE/M/Misc.h>
#include <RE/S/Setting.h>
#include <RE/S/Sky.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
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

		// Farther grass moves too little on screen to be worth the time.
		constexpr float kLeansWithin = 3000.0f;
		// The game's own clock for shaders, which stands still while the game is paused.
		constexpr std::size_t kGameTimer = 4;

		float SettingOr(const char* name, float usual)
		{
			auto* setting = RE::GetINISetting(name);
			return setting ? setting->GetFloat() : usual;
		}

		const GrassWindSettings& ReadGrassWind()
		{
			static const GrassWindSettings settings{ SettingOr("fGrassWindMagnitudeMin:Grass", 5.0f), SettingOr("fGrassWindMagnitudeMax:Grass", 125.0f),
				SettingOr("fWindGrassMultiplier:Display", 1.0f) };
			return settings;
		}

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

		// All distant trees share one picture, which the game may keep beside them.
		const RE::NiSourceTexture* PictureOf(RE::BSShaderProperty& property, CopiedThing thing)
		{
			const auto* own = property.GetBaseTexture();
			return own || thing != CopiedThing::kDistantTree ? own : static_cast<const RE::NiSourceTexture*>(RE::BGSDistantTreeBlock::GetAtlasTexture().get());
		}

		std::pair<float, float> BrightnessRange(std::span<const std::uint16_t> halves, std::size_t stride)
		{
			constexpr std::size_t kBrightness = 3;
			std::pair range{ std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest() };
			for (std::size_t i = kBrightness; i < halves.size(); i += stride) {
				const float value = HalfToFloat(halves[i]);
				range = { std::min(range.first, value), std::max(range.second, value) };
			}
			return range;
		}

		InstanceLook LookOf(const RE::BSMultiStreamInstanceTriShape& shape, const RE::BSShaderProperty& property, Vec3 tint)
		{
			InstanceLook look;
			look.tint = tint;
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
		for (auto& [buffer, placed] : groups_)
			Remove(placed);
		groups_.clear();
		tufts_.clear();
	}

	void CopiesTracker::Show(Placed& placed, bool visible)
	{
		for (const auto& stand : placed.stands)
			runtime_.ShowRetained(stand.retained, visible);
		placed.visible = visible;
	}

	void CopiesTracker::Remove(Placed& placed)
	{
		for (const auto& stand : placed.stands)
			runtime_.DestroyRetained(stand.retained);
		placed.stands.clear();
		placed.visible = false;
	}

	void CopiesTracker::BeginFrame()
	{
		++frame_;
		const auto* sky = RE::Sky::GetSingleton();
		windStrength_ = sky ? GrassWindStrength(sky->windSpeed, ReadGrassWind()) * settings_.grassWind : 0.0f;
		windTimer_ = RE::BSShaderManager::State::GetSingleton().timerValues[kGameTimer];
	}

	CopiesTracker::Tuft CopiesTracker::TuftOf(RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing)
	{
		auto&       property = *shape.GetGeometryRuntimeData().shaderProperty;
		const auto* buffers = shape.GetGeometryRuntimeData().rendererData;
		if (!buffers || !buffers->rawVertexData || !buffers->rawIndexData)
			return {};
		const auto material = materials_.ForCopies(PictureOf(property, thing));
		const auto& counts = shape.GetTrishapeRuntimeData();
		const auto  source = MixHash(HashText("copies"), reinterpret_cast<std::uintptr_t>(buffers->vertexBuffer));
		const auto  sized = MixHash(source, (std::uint64_t{ counts.vertexCount } << 32) | counts.triangleCount);
		const auto  key = MixHash(sized, reinterpret_cast<std::uintptr_t>(material.get()));
		auto&       entry = tufts_[key];
		if (auto shared = entry.mesh.lock())
			return { std::move(shared), entry.bend };

		const auto decode = [&](bool withBend) {
			return DecodeVertices(reinterpret_cast<const std::byte*>(buffers->rawVertexData), counts.vertexCount,
				std::bit_cast<std::uint64_t>(buffers->vertexDesc), { .vertexAlpha = withBend });
		};
		auto mesh = decode(false);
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
			return {};
		FillMissingNormals(mesh.vertices, surface.indices);
		Tuft created{ runtime_.CreateMesh(key, mesh, { &surface, 1 }), FitBend(decode(true).vertices) };
		entry = { created.mesh, created.bend };
		return created;
	}

	void CopiesTracker::Place(Placed& placed, const Group& group, RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing)
	{
		auto&       property = *shape.GetGeometryRuntimeData().shaderProperty;
		const auto  halves = HalvesOf(group);
		const auto  stride = halves.size() / group.instanceCount;
		if (stride == 0)
			return;

		std::vector<ShadedTufts> shades;
		if (thing == CopiedThing::kGrass)
			shades = DecodeTufts(halves, stride, property.flags.any(Flag::kUniformScale));
		else if (auto trees = DecodeDistantTrees(halves, stride); !trees.empty())
			shades.push_back({ 1.0f, std::move(trees) });

		const auto  world = game::ToGameTransform(shape.world);
		const char* name = shape.name.c_str();
		if (settings_.verboseLog) {
			const auto at = shades.empty() ? Vec3{} : world.Apply(shades.front().copies.front().Apply({}));
			const auto [darkest, brightest] = BrightnessRange(halves, stride);
			log::debug("{} '{}': {} copies in {} shades, {:.2f} to {:.2f}, {} halves each, first at ({:.0f}, {:.0f}, {:.0f}), box ({:.0f}, {:.0f}, {:.0f}) by ({:.0f}, {:.0f}, {:.0f}), seen from {:.0f}",
				thing == CopiedThing::kGrass ? "grass" : "distant tree", name ? name : "", group.instanceCount, shades.size(), darkest, brightest, stride,
				at.x, at.y, at.z, group.center.x, group.center.y, group.center.z, group.size.x, group.size.y, group.size.z,
				shape.GetMultiStreamTrishapeRuntimeData().renderDistance);
		}
		if (shades.empty())
			return;
		const auto tuft = TuftOf(shape, thing);
		placed.mesh = tuft.mesh;
		if (!placed.mesh)
			return;
		placed.leans = thing == CopiedThing::kGrass && tuft.bend.Bends() && settings_.grassWind > 0.0f;
		if (thing == CopiedThing::kGrass)
			placed.tint = grassTint_;
		for (auto& [brightness, copies] : shades) {
			const auto retained = runtime_.CreateRetained(*placed.mesh, ToTraced(world), LookOf(shape, property, placed.tint * brightness), copies);
			if (retained)
				placed.stands.push_back({ retained, brightness, std::move(copies) });
		}
		placed.visible = !placed.stands.empty();
		if (!placed.leans)
			return;
		placed.wavePeriod = static_cast<const RE::BSGrassShaderProperty&>(property).GetGrassRuntimeData().wavePeriod;
		placed.bend = tuft.bend;
		log::debug("grass bends {:.3f} at the ground and {:.4f} per unit of height, wave period {:.2f}, wind {:.1f}", placed.bend.atGround,
			placed.bend.perHeight, placed.wavePeriod, windStrength_);
	}

	void CopiesTracker::ShadeGrass(Vec3 share)
	{
		// Every step describes all grass anew.
		constexpr float kSmallestStep = 0.02f;
		if (std::max({ std::abs(share.x - grassTint_.x), std::abs(share.y - grassTint_.y), std::abs(share.z - grassTint_.z) }) < kSmallestStep)
			return;
		grassTint_ = share;
		log::debug("grass is ({:.2f}, {:.2f}, {:.2f}) as bright as the ground", share.x, share.y, share.z);
	}

	void CopiesTracker::Restyle(const Placed& placed, const RE::BSMultiStreamInstanceTriShape& shape)
	{
		const auto  world = ToTraced(game::ToGameTransform(shape.world));
		const auto& property = *shape.GetGeometryRuntimeData().shaderProperty;
		for (const auto& stand : placed.stands)
			runtime_.RestyleRetained(stand.retained, *placed.mesh, world, LookOf(shape, property, placed.tint * stand.brightness), stand.copies);
	}

	bool CopiesTracker::Lean(Placed& placed, const RE::BSMultiStreamInstanceTriShape& shape, float distance)
	{
		if (!placed.leans)
			return false;
		const float strength = windStrength_ * FadeToStill(distance, kLeansWithin);
		const float time = GrassWindTime(windTimer_, placed.wavePeriod);
		// Grass that just came to a rest is told so once.
		const bool described = strength > 0.0f || placed.leaning;
		if (described) {
			const auto      world = game::ToGameTransform(shape.world);
			const GrassLean lean{ placed.bend, strength, time, placed.leaning ? placed.windTime : time, world.translation.x + world.translation.y };
			const auto&     property = *shape.GetGeometryRuntimeData().shaderProperty;
			for (const auto& stand : placed.stands)
				runtime_.LeanRetained(stand.retained, lean, *placed.mesh, ToTraced(world), LookOf(shape, property, placed.tint * stand.brightness), stand.copies);
		}
		placed.leaning = strength > 0.0f;
		placed.windTime = time;
		return described;
	}

	void CopiesTracker::Track(RE::BSMultiStreamInstanceTriShape& shape, CopiedThing thing, Vec3 eye, WorkBudget<>& budget)
	{
		auto& property = *shape.GetGeometryRuntimeData().shaderProperty;
		const bool loaded = game::TextureOf(PictureOf(property, thing)) != nullptr;
		const auto& data = shape.GetMultiStreamTrishapeRuntimeData();
		const float reach = thing == CopiedThing::kDistantTree ? std::numeric_limits<float>::infinity() : ReachOf(data.renderDistance);
		for (const auto* group : data.instanceGroups) {
			auto* buffer = group && group->vertexBuffer ? reinterpret_cast<ID3D11Buffer*>(group->vertexBuffer->buffer) : nullptr;
			if (!buffer || group->instanceCount == 0)
				continue;
			auto       found = groups_.find(buffer);
			const bool known = found != groups_.end();
			const float distance = DistanceTo(*group, eye);
			if (distance > (known ? reach * kKeepShare : reach))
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
			if (!placed.visible)
				Show(placed, true);
			const Vec3 tint = thing == CopiedThing::kGrass ? grassTint_ : placed.tint;
			const bool repainted = tint != placed.tint;
			placed.tint = tint;
			if (!Lean(placed, shape, distance) && repainted)
				Restyle(placed, shape);
		}
	}

	void CopiesTracker::HideUnseen()
	{
		for (auto it = groups_.begin(); it != groups_.end();) {
			auto& placed = it->second;
			if (placed.lastSeen != frame_ && placed.visible)
				Show(placed, false);
			if (frame_ - placed.lastSeen <= kForgetAfterFrames) {
				++it;
				continue;
			}
			Remove(placed);
			it = groups_.erase(it);
		}
		std::erase_if(tufts_, [](const auto& tuft) { return tuft.second.mesh.expired(); });
	}
}
