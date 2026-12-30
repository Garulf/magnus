#include "scene/shapes.h"

#include "core/hash.h"
#include "core/lighting.h"
#include "log.h"
#include "scene/game.h"

#include <RE/B/BSLeafAnimNode.h>
#include <RE/B/BSLightingShaderMaterialHairTint.h>
#include <RE/M/Misc.h>
#include <RE/S/Setting.h>
#include <RE/U/UI.h>

#include <algorithm>
#include <cmath>
#include <span>

namespace magnus
{
	namespace
	{
		using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
		using ShapeType = RE::BSGeometry::Type;

		constexpr std::uint64_t kForgetAfterFrames = 300;
		constexpr std::uint64_t kSweepEveryFrames = 60;
		constexpr std::uint64_t kLogEveryFrames = 300;

		RE::BSLightingShaderProperty* LightingPropertyOf(RE::BSTriShape& shape)
		{
			static const REL::Relocation<const RE::NiRTTI*> lighting{ RE::NiRTTI_BSLightingShaderProperty };
			auto* property = shape.GetGeometryRuntimeData().shaderProperty.get();
			return property && property->GetRTTI() == lighting.get() ? static_cast<RE::BSLightingShaderProperty*>(property) : nullptr;
		}

		const RE::BSWaterShaderProperty* WaterPropertyOf(RE::BSTriShape& shape)
		{
			static const REL::Relocation<const RE::NiRTTI*> water{ RE::NiRTTI_BSWaterShaderProperty };
			const auto* property = shape.GetGeometryRuntimeData().shaderProperty.get();
			return property && property->GetRTTI() == water.get() ? static_cast<const RE::BSWaterShaderProperty*>(property) : nullptr;
		}

		const RE::BSWaterShaderMaterial& MaterialOf(const RE::BSWaterShaderProperty& property)
		{
			return *static_cast<const RE::BSWaterShaderMaterial*>(property.material);
		}

		const RE::BSLightingShaderMaterialBase* MaterialOf(const RE::BSLightingShaderProperty& property)
		{
			return static_cast<const RE::BSLightingShaderMaterialBase*>(property.material);
		}

		bool HasPlainTriangles(RE::BSTriShape& shape)
		{
			switch (shape.GetType().get()) {
			case ShapeType::kTriShape:
			case ShapeType::kDynamicTriShape:
			case ShapeType::kMeshLODTriShape:
			case ShapeType::kSubIndexTriShape:
			case ShapeType::kMultiIndexTriShape:
				return true;
			default:
				return false;
			}
		}

		bool IsDistantLod(const RE::BSLightingShaderProperty& property)
		{
			return property.flags.any(Flag::kLODLandscape, Flag::kLODObjects) ||
			       property.material->GetFeature() == RE::BSShaderMaterial::Feature::kLODObjectsHD;
		}

		const RE::NiSkinInstance* SkinOf(RE::BSTriShape& shape)
		{
			auto*      skin = shape.GetGeometryRuntimeData().skinInstance.get();
			const bool usable = skin && skin->skinData && skin->boneWorldTransforms && skin->skinPartition &&
			                    skin->skinPartition->numPartitions > 0;
			return usable ? skin : nullptr;
		}

		// Armour hides the body parts below it by turning off partitions of the skin.
		bool PartitionVisible(const RE::NiSkinInstance& skin, std::uint32_t index)
		{
			static const REL::Relocation<const RE::NiRTTI*> dismember{ RE::NiRTTI_BSDismemberSkinInstance };
			if (skin.GetRTTI() != dismember.get())
				return true;
			const auto& parts = static_cast<const RE::BSDismemberSkinInstance&>(skin).GetRuntimeData();
			return !parts.partitions || index >= static_cast<std::uint32_t>(parts.numPartitions) || parts.partitions[index].visible;
		}

		struct ShapeSource
		{
			const std::byte*                            vertices{ nullptr };
			std::size_t                                 vertexCount{ 0 };
			std::uint64_t                               descriptor{ 0 };
			std::vector<std::span<const std::uint16_t>> triangles;
		};

		// Distant buildings of a loaded cell are turned off one by one: each cell has a stretch of the triangles.
		// The first stretch keeps its numbers in other places than the rest.
		std::vector<std::span<const std::uint16_t>> VisibleStretches(const RE::BSSubIndexTriShape& shape, std::span<const std::uint16_t> indices)
		{
			const auto& data = shape.GetSubIndexedTrishapeRuntimeData();
			if (data.nonSegmented || !data.segmentData || data.numSegments == 0)
				return { indices };
			std::vector<std::span<const std::uint16_t>> stretches;
			for (std::uint32_t i = 0; i < data.numSegments; ++i) {
				const auto&       segment = data.segmentData[i];
				const std::size_t count = std::size_t{ i == 0 ? segment.numTris : segment.unkTriCount } * 3;
				const bool        visible = (i == 0 ? segment.flags : segment.unkFlags) != 0;
				if (visible && count > 0 && segment.index + count <= indices.size())
					stretches.push_back(indices.subspan(segment.index, count));
			}
			return stretches;
		}

		std::uint64_t DescriptorOf(const RE::BSGraphics::VertexDesc& layout)
		{
			return std::bit_cast<std::uint64_t>(layout);
		}

		ShapeSource RigidSource(RE::BSTriShape& shape, IndexReadback& sharedIndices)
		{
			const auto* buffers = shape.GetGeometryRuntimeData().rendererData;
			if (!buffers || !buffers->rawVertexData)
				return {};
			const auto&       counts = shape.GetTrishapeRuntimeData();
			const std::size_t indexCount = std::size_t{ counts.triangleCount } * 3;
			const auto        indices = buffers->rawIndexData ?
			                                std::span<const std::uint16_t>(buffers->rawIndexData, indexCount) :
			                                sharedIndices.Read(reinterpret_cast<ID3D11Buffer*>(buffers->indexBuffer), indexCount);
			auto stretches = shape.GetType() == ShapeType::kSubIndexTriShape && !indices.empty() ?
			                     VisibleStretches(static_cast<const RE::BSSubIndexTriShape&>(shape), indices) :
			                     std::vector{ indices };
			return { reinterpret_cast<const std::byte*>(buffers->rawVertexData), counts.vertexCount, DescriptorOf(buffers->vertexDesc),
				std::move(stretches) };
		}

		// How far a ray goes before it meets the shape.
		std::optional<float> DistanceTo(const ShapeSource& source, const GameTransform& world, Vec3 origin, Vec3 direction)
		{
			const auto                 mesh = DecodeVertices(source.vertices, source.vertexCount, source.descriptor, { .vertexColors = false });
			std::vector<std::uint32_t> indices;
			for (const auto triangles : source.triangles)
				AppendTriangles(triangles, mesh.vertices.size(), indices);

			const auto           place = [&](std::uint32_t index) {
				const auto& position = mesh.vertices[index].position;
				return world.Apply({ position[0], position[1], position[2] });
			};
			std::optional<float> nearest;
			for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
				const auto distance = MeetTriangle(origin, direction, place(indices[i]), place(indices[i + 1]), place(indices[i + 2]));
				if (distance && (!nearest || *distance < *nearest))
					nearest = distance;
			}
			return nearest;
		}

		ShapeSource SkinnedSource(const RE::NiSkinInstance& skin)
		{
			const auto& partitions = *skin.skinPartition;
			const auto* first = partitions.partitions[0].buffData;
			if (!first || !first->rawVertexData)
				return {};

			// The partitions share one vertex buffer and differ in their triangles.
			ShapeSource source{ reinterpret_cast<const std::byte*>(first->rawVertexData), partitions.vertexCount, DescriptorOf(first->vertexDesc), {} };
			for (std::uint32_t i = 0; i < partitions.numPartitions; ++i) {
				const auto& partition = partitions.partitions[i];
				if (partition.buffData && partition.buffData->rawIndexData && PartitionVisible(skin, i))
					source.triangles.emplace_back(partition.buffData->rawIndexData, std::size_t{ partition.triangles } * 3);
			}
			return source;
		}

		class LockedPositions
		{
		public:
			explicit LockedPositions(RE::BSDynamicTriShape& shape) :
				data_(shape.GetDynamicTrishapeRuntimeData())
			{
				data_.lock.Lock();
			}
			~LockedPositions() { data_.lock.Unlock(); }
			LockedPositions(const LockedPositions&) = delete;
			LockedPositions& operator=(const LockedPositions&) = delete;

			std::span<const float> Values() const
			{
				if (!data_.dynamicData)
					return {};
				return { static_cast<const float*>(data_.dynamicData), data_.dataSize / sizeof(float) };
			}

		private:
			RE::BSDynamicTriShape::DYNAMIC_TRISHAPE_RUNTIME_DATA& data_;
		};

		const RE::BSGraphics::TriShape* BuffersOf(RE::BSTriShape& shape)
		{
			const auto* skin = SkinOf(shape);
			return skin ? skin->skinPartition->partitions[0].buffData : shape.GetGeometryRuntimeData().rendererData;
		}

		// On trees it says how far a branch sways.
		bool UsesVertexAlpha(const RE::BSLightingShaderProperty& property)
		{
			return property.flags.any(Flag::kVertexAlpha) && !property.flags.any(Flag::kTreeAnim) &&
			       property.material->GetFeature() != RE::BSShaderMaterial::Feature::kTreeAnim;
		}

		std::optional<Vec3> HairTintOf(const RE::BSLightingShaderMaterialBase& material)
		{
			if (material.GetFeature() != RE::BSShaderMaterial::Feature::kHairTint)
				return std::nullopt;
			return game::ToVec3(static_cast<const RE::BSLightingShaderMaterialHairTint&>(material).tintColor);
		}

		Tiling TilingOf(const RE::BSLightingShaderMaterialBase& material)
		{
			const auto& offset = material.texCoordOffset[0];
			const auto& repeats = material.texCoordScale[0];
			if (IsTerrain(material) || !std::isfinite(offset.x + offset.y + repeats.x + repeats.y))
				return {};
			return { { offset.x, offset.y }, { repeats.x, repeats.y } };
		}

		// Changes whenever the game gives the shape other geometry, textures or render state.
		std::uint64_t IdentityOf(RE::BSTriShape& shape, const RE::BSLightingShaderProperty& property)
		{
			const auto&   geometry = shape.GetGeometryRuntimeData();
			std::uint64_t hash = kHashSeed;
			const auto    mix = [&hash](const auto* pointer) { hash = MixHash(hash, reinterpret_cast<std::uintptr_t>(pointer)); };

			if (const auto* skin = SkinOf(shape)) {
				mix(skin);
				mix(skin->skinPartition.get());
				for (std::uint32_t i = 0; i < skin->skinPartition->numPartitions; ++i)
					hash = MixHash(hash, PartitionVisible(*skin, i));
			}
			if (const auto* buffers = BuffersOf(shape)) {
				mix(buffers->vertexBuffer);
				mix(buffers->indexBuffer);
			}

			const auto& material = *MaterialOf(property);
			mix(game::TextureOf(material.diffuseTexture.get()));
			mix(game::TextureOf(material.normalTexture.get()));
			if (IsTerrain(material)) {
				for (const auto& layer : static_cast<const RE::BSLightingShaderMaterialLandscape&>(material).landscapeDiffuseTexture)
					mix(game::TextureOf(layer.get()));
			}
			if (const auto laidOn = LaidOnOf(shape))
				mix(game::TextureOf(laidOn->material->diffuseTexture.get()));
			if (IsSkin(material))
				hash = MixHash(hash, SkinToneHash(material));
			if (const auto tint = HairTintOf(material))
				hash = HashBytes(&*tint, sizeof(*tint), hash);
			hash = MixHash(hash, GlowHash(property));
			if (const auto* alpha = geometry.alphaProperty.get())
				hash = MixHash(hash, alpha->alphaFlags | static_cast<std::uint64_t>(alpha->alphaThreshold) << 16);
			if (shape.GetType() == ShapeType::kSubIndexTriShape) {
				const auto& data = static_cast<const RE::BSSubIndexTriShape&>(shape).GetSubIndexedTrishapeRuntimeData();
				for (std::uint32_t i = 0; data.segmentData && i < data.numSegments; ++i)
					hash = MixHash(hash, i == 0 ? data.segmentData[i].flags : data.segmentData[i].unkFlags);
			}
			return MixHash(hash, property.flags.underlying());
		}

		// Changes when other parts of a distant shape are covered by the detailed land.
		std::uint64_t CoverHash(const RE::BSTriShape& shape, const DetailedLand& detailed)
		{
			const auto& bound = shape.worldBound;
			return detailed.Reaches(game::ToVec3(bound.center), bound.radius) ? HashBytes(&detailed, sizeof(detailed)) : 0;
		}

		std::uint64_t IdentityOfWater(RE::BSTriShape& shape, const RE::BSWaterShaderProperty& property)
		{
			std::uint64_t hash = kHashSeed;
			const auto    mix = [&hash](const void* pointer) { hash = MixHash(hash, reinterpret_cast<std::uintptr_t>(pointer)); };
			if (const auto* buffers = BuffersOf(shape)) {
				mix(buffers->vertexBuffer);
				mix(buffers->indexBuffer);
			}
			mix(property.material);
			mix(game::TextureOf(MaterialOf(property).normalTexture1.get()));
			// The waves are laid over the world, so they change with the plane's place.
			return HashBytes(&shape.world.translate, sizeof(shape.world.translate), hash);
		}

		std::uint64_t IdentityOfEffect(RE::BSTriShape& shape, const EffectSource& effect)
		{
			std::uint64_t hash = effect.Identity();
			if (const auto* buffers = BuffersOf(shape)) {
				hash = MixHash(hash, reinterpret_cast<std::uintptr_t>(buffers->vertexBuffer));
				hash = MixHash(hash, reinterpret_cast<std::uintptr_t>(buffers->indexBuffer));
			}
			const auto* alpha = shape.GetGeometryRuntimeData().alphaProperty.get();
			return alpha ? MixHash(hash, alpha->alphaFlags) : hash;
		}

		float MeanRed(std::span<const SceneVertex> vertices)
		{
			float sum = 0.0f;
			for (const auto& vertex : vertices)
				sum += static_cast<float>(vertex.color >> 16 & 0xFF) / 255.0f;
			return vertices.empty() ? 1.0f : sum / static_cast<float>(vertices.size());
		}

		remixapi_InstanceCategoryFlags DecalCategoryOf(const RE::BSShaderProperty& property)
		{
			if (property.flags.any(Flag::kDynamicDecal))
				return REMIXAPI_INSTANCE_CATEGORY_BIT_DECAL_DYNAMIC;
			return property.flags.any(Flag::kDecal) ? REMIXAPI_INSTANCE_CATEGORY_BIT_DECAL_STATIC : 0;
		}

		// Light passes through particles, so a flame does not shade the room from the fire's own light.
		remixapi_InstanceCategoryFlags CategoryOfEffect(const EffectSource& effect, const RE::BSShaderProperty& property)
		{
			constexpr float kMostlyLit = 0.5f;
			const auto      decal = DecalCategoryOf(property);
			return decal || effect.LitShare() >= kMostlyLit ? decal : REMIXAPI_INSTANCE_CATEGORY_BIT_PARTICLE;
		}

		InstanceLook LookOf(RE::BSTriShape& shape, const RE::BSLightingShaderProperty& property, bool vertexColors)
		{
			InstanceLook look;
			if (const auto* alpha = shape.GetGeometryRuntimeData().alphaProperty.get())
				look.alpha = DecodeAlpha(alpha->alphaFlags, alpha->alphaThreshold);
			look.doubleSided = property.flags.any(Flag::kTwoSided);
			look.vertexColors = vertexColors;
			look.vertexAlpha = vertexColors && UsesVertexAlpha(property);
			look.categories = DecalCategoryOf(property);
			return look;
		}

		// The game hangs the light of a torch or lantern on a node of this name.
		bool HoldsLamp(const RE::BSTriShape& shape)
		{
			constexpr float                kLargestLamp = 40.0f;
			static const RE::BSFixedString kLampNode("AttachLight");
			return shape.worldBound.radius < kLargestLamp && shape.parent && shape.parent->GetObjectByName(kLampNode);
		}

		InstanceLook LookNow(InstanceLook look, bool inHands)
		{
			if (inHands)
				look.categories |= REMIXAPI_INSTANCE_CATEGORY_BIT_VIEW_MODEL;
			return look;
		}

		float GameShadowDistance()
		{
			constexpr float kUsual = 8000.0f;
			static const auto* setting = RE::GetINISetting("fShadowDistance:Display");
			return setting ? setting->GetFloat() : kUsual;
		}

		// Nobody sees a far waterfall miss a frame, and there can be hundreds of them.
		std::uint64_t FramesBetweenMoves(const RE::BSTriShape& shape, Vec3 eye)
		{
			constexpr float kNear = 2000.0f;
			constexpr float kFar = 6000.0f;
			const Vec3      away = game::ToVec3(shape.worldBound.center) - eye;
			const float     distance = std::sqrt(Dot(away, away)) - shape.worldBound.radius;
			return distance < kNear ? 1 : distance < kFar ? 3 : 8;
		}

		std::uint64_t ContentHash(const DecodedMesh& mesh, std::span<const Surface> surfaces)
		{
			std::uint64_t hash = HashBytes(mesh.vertices.data(), mesh.vertices.size() * sizeof(SceneVertex));
			for (const auto& surface : surfaces) {
				hash = HashBytes(surface.indices.data(), surface.indices.size() * sizeof(std::uint32_t), hash);
				hash = MixHash(hash, reinterpret_cast<std::uintptr_t>(surface.material ? surface.material->Handle() : nullptr));
			}
			return hash;
		}
	}

	ShapeTracker::ShapeTracker(Runtime& runtime, const Settings& settings) :
		runtime_(runtime), settings_(settings), materials_(runtime, settings), particles_(runtime, settings, materials_),
		copies_(runtime, settings, materials_)
	{}

	ShapeTracker::~ShapeTracker()
	{
		Clear();
	}

	void ShapeTracker::Clear()
	{
		for (auto& [shape, entry] : shapes_)
			Release(entry);
		shapes_.clear();
		skinnedNow_.clear();
		handsNow_.clear();
		particlesNow_.clear();
		particles_.Clear();
		copies_.Clear();
		reported_.clear();
		meshes_.clear();
		materials_.ForgetUnused();
	}

	void ShapeTracker::Update(std::span<RE::NiAVObject* const> roots, const RE::NiAVObject* excluded, Vec3 eye)
	{
		++frame_;
		eye_ = eye;
		if (const auto now = game::LoadedLand(eye); now != detailed_) {
			detailed_ = now;
			log::debug("detailed land around ({:.0f}, {:.0f}), {:.0f} to each side", now.centerX, now.centerY, now.halfSize);
		}
		shadowDistance_ = GameShadowDistance();
		if (auto* scene = game::WorldScene())
			windMagnitude_ = scene->GetWindMagnitude();
		AdvanceWind();
		copies_.BeginFrame();
		skinnedNow_.clear();
		handsNow_.clear();
		particlesNow_.clear();
		waiting_ = 0;
		animating_ = {};
		materials_.PaintAgain();
		budget_.Refill(std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float, std::milli>(settings_.meshBudgetMs)));
		const auto start = Clock::now();
		for (auto* root : roots)
			Visit(*root, excluded);
		HideAndForget();
		LogProgress(Clock::now() - start);
	}

	void ShapeTracker::AddHands(RE::NiAVObject& hands, Vec3 shift)
	{
		handsShift_ = shift;
		// The game hides the whole branch outside of its own drawing.
		VisitChildren(hands, nullptr);
		handsShift_.reset();
	}

	void ShapeTracker::LogProgress(std::chrono::duration<float, std::milli> walk)
	{
		if (settings_.verboseLog && frame_ % kLogEveryFrames == 0)
			log::debug("walk: {} shapes, {} waiting for a mesh, {:.1f} ms, effects {:.1f} ms of it", shapes_.size(), waiting_, walk.count(),
				std::chrono::duration<float, std::milli>(animating_).count());
	}

	void ShapeTracker::Visit(RE::NiAVObject& object, const RE::NiAVObject* excluded)
	{
		if (&object == excluded)
			return;
		if (game::IsHidden(object)) {
			if (auto* shape = object.AsTriShape())
				Report(*shape, "hidden by the game");
			return;
		}
		if (auto* shape = object.AsTriShape()) {
			if (auto* property = LightingPropertyOf(*shape))
				Track(*shape, *property);
			else if (const auto* water = WaterPropertyOf(*shape))
				TrackWater(*shape, *water);
			else if (const auto* effect = EffectPropertyOf(*shape))
				TrackEffect(*shape, *effect);
			else if (const auto thing = CopiedThingOf(*shape))
				TrackCopies(*shape, *thing);
			else
				Report(*shape, "no lighting shader");
			return;
		}
		if (auto* particles = object.AsParticlesGeom()) {
			if (settings_.particles)
				particlesNow_.push_back({ particles, handsShift_.value_or(Vec3{}) });
			return;
		}
		VisitChildren(object, excluded);
	}

	void ShapeTracker::VisitChildren(RE::NiAVObject& object, const RE::NiAVObject* excluded)
	{
		auto* node = object.AsNode();
		if (!node)
			return;
		auto& children = node->GetChildren();
		if (const auto* choice = node->AsSwitchNode()) {
			const auto index = static_cast<std::uint32_t>(choice->GetSwitchRuntimeData().index);
			if (index < children.size() && children[static_cast<std::uint16_t>(index)])
				Visit(*children[static_cast<std::uint16_t>(index)], excluded);
			return;
		}
		for (const auto& child : children) {
			if (child)
				Visit(*child, excluded);
		}
	}

	void ShapeTracker::Track(RE::BSTriShape& shape, RE::BSLightingShaderProperty& property)
	{
		if (!property.material || !HasPlainTriangles(shape) || property.flags.any(Flag::kRefraction)) {
			Report(shape, "unsupported");
			return;
		}
		const bool skinned = SkinOf(shape) != nullptr;
		const bool terrain = IsTerrain(*property.material);
		if (skinned ? !settings_.skinned : terrain ? !settings_.terrain : !settings_.distantLod && IsDistantLod(property)) {
			Report(shape, "turned off in the settings");
			return;
		}

		auto identity = IdentityOf(shape, property);
		if (property.flags.any(Flag::kLODLandscape))
			identity = MixHash(identity, CoverHash(shape, detailed_));
		if (materials_.IsSnowyTree(property))
			identity = MixHash(identity, HashText("snowy"));
		const auto tiling = TilingOf(*MaterialOf(property));
		if (!skinned && Scrolls(shape, tiling))
			identity = MixHash(identity, HashText("scrolls"));
		auto* entry = Refresh(shape, identity, skinned, [&](Entry& stale) { Build(stale, property); });
		if (!entry)
			return;
		if (terrain)
			Report(shape, "none, the ground is shown");
		else if (entry->look.alpha.blend)
			Report(shape, "none, it is shown blended");
		if (entry->skinned)
			skinnedNow_.push_back(entry);
		else {
			LetSunPass(*entry, property);
			Scroll(*entry, tiling);
			Place(*entry);
			Flutter(*entry, property);
		}
	}

	void ShapeTracker::TrackWater(RE::BSTriShape& shape, const RE::BSWaterShaderProperty& property)
	{
		using WaterFlag = RE::BSWaterShaderProperty::WaterFlag;
		if (!settings_.water || !property.material || !HasPlainTriangles(shape)) {
			Report(shape, "water, turned off or unsupported");
			return;
		}
		// The ripples around a wading character are a second plane over the same water.
		if (property.waterFlags.any(WaterFlag::kDisplacement) || (!settings_.distantLod && property.waterFlags.any(WaterFlag::kLODWater))) {
			Report(shape, "water, ripples or distant");
			return;
		}
		auto identity = IdentityOfWater(shape, property);
		if (property.waterFlags.any(WaterFlag::kLODWater))
			identity = MixHash(identity, CoverHash(shape, detailed_));
		if (auto* entry = Refresh(shape, identity, false, [&](Entry& stale) { BuildWater(stale, property); })) {
			Report(shape, "none, the water is shown");
			Place(*entry);
		}
	}

	void ShapeTracker::TrackEffect(RE::BSTriShape& shape, const RE::BSEffectShaderProperty& property)
	{
		const EffectSource effect(property);
		if (!settings_.effects || !HasPlainTriangles(shape) || SkinOf(shape) || effect.Has(Flag::kRefraction)) {
			Report(shape, "effect, turned off or unsupported");
			return;
		}
		const char* name = shape.name.c_str();
		if (OnlyFakesLight(name ? name : "", game::NameOf(effect.Picture()), effect.Has(Flag::kFalloff), effect.Has(Flag::kSoftEffect))) {
			Report(shape, "effect, it only fakes light");
			return;
		}
		if (auto* entry = Refresh(shape, IdentityOfEffect(shape, effect), false, [&](Entry& stale) { BuildEffect(stale, effect); })) {
			Report(shape, "none, the effect is shown");
			const auto start = Clock::now();
			if ((frame_ + entry->effect->turn) % FramesBetweenMoves(shape, eye_) == 0)
				Animate(*entry, effect);
			animating_ += Clock::now() - start;
			Place(*entry);
		}
	}

	void ShapeTracker::TrackCopies(RE::BSTriShape& shape, CopiedThing thing)
	{
		const bool wanted = thing == CopiedThing::kGrass ? settings_.grass : settings_.distantLod;
		if (!wanted || shape.GetType() != ShapeType::kMultiStreamInstanceTriShape) {
			Report(shape, "copies, turned off or unsupported");
			return;
		}
		copies_.Track(static_cast<RE::BSMultiStreamInstanceTriShape&>(shape), thing, eye_, budget_);
	}

	template <class Builder>
	ShapeTracker::Entry* ShapeTracker::Refresh(RE::BSTriShape& shape, std::uint64_t identity, bool skinned, Builder&& build)
	{
		auto found = shapes_.find(&shape);
		if (found == shapes_.end() || found->second.identity != identity) {
			if (!budget_.Left()) {
				++waiting_;
				if (found != shapes_.end())
					found->second.lastSeen = frame_;
				return nullptr;
			}
			if (found == shapes_.end())
				found = shapes_.try_emplace(&shape).first;
			auto& stale = found->second;
			Release(stale);
			stale.shape = &shape;
			if (const auto* buffers = BuffersOf(shape)) {
				stale.buffers = {
					reinterpret_cast<ID3D11Buffer*>(buffers->vertexBuffer),
					reinterpret_cast<ID3D11Buffer*>(buffers->indexBuffer)
				};
			}
			stale.identity = identity;
			stale.skinned = skinned;
			budget_.Spend([&] { build(stale); });
		}

		auto& entry = found->second;
		entry.lastSeen = frame_;
		entry.handsShift = handsShift_;
		if (!entry.mesh) {
			Report(shape, "no mesh");
			return nullptr;
		}
		return &entry;
	}

	void ShapeTracker::Report(RE::BSTriShape& shape, std::string_view reason)
	{
		if (!settings_.verboseLog || !reported_.insert(&shape).second)
			return;
		const auto& runtime = shape.GetGeometryRuntimeData();
		const auto* property = runtime.shaderProperty.get();
		const auto* shader = property ? property->GetRTTI() : nullptr;
		const auto* material = shader && LightingPropertyOf(shape) ? LightingPropertyOf(shape)->material : nullptr;
		const auto* buffers = BuffersOf(shape);
		const auto& counts = shape.GetTrishapeRuntimeData();
		const auto& bound = shape.worldBound;
		log::debug("missing: {} | '{}' {} feature {} | centre ({:.0f}, {:.0f}, {:.0f}) radius {:.0f} | {} vertices, {} triangles, raw data {} {}, buffer {} | alpha state {:#x}, material alpha {:.2f}, flags {:#x}",
			reason, shape.name.c_str() ? shape.name.c_str() : "", shader ? shader->name : "no shader",
			material ? static_cast<int>(material->GetFeature()) : -1, bound.center.x, bound.center.y, bound.center.z, bound.radius,
			counts.vertexCount, counts.triangleCount, buffers && buffers->rawVertexData, buffers && buffers->rawIndexData, buffers && buffers->indexBuffer,
			runtime.alphaProperty ? runtime.alphaProperty->alphaFlags : 0, property ? property->alpha : -1.0f, property ? property->flags.underlying() : 0);
	}

	void ShapeTracker::LogSunBlockers(Vec3 towardsSun)
	{
		constexpr std::uint64_t kEveryFrames = 300;
		if (!settings_.verboseLog || frame_ < nextSunReport_)
			return;
		nextSunReport_ = frame_ + kEveryFrames;
		int found = 0;
		for (const auto& [address, entry] : shapes_) {
			if (entry.lastSeen != frame_ || !entry.mesh || entry.skinned || !entry.visible)
				continue;
			auto&       shape = *entry.shape;
			const auto& bounds = shape.worldBound;
			if (!MeetsBall(eye_, towardsSun, game::ToVec3(bounds.center), bounds.radius))
				continue;
			const auto distance = DistanceTo(RigidSource(shape, sharedIndices_), game::ToGameTransform(shape.world), eye_, towardsSun);
			if (!distance)
				continue;
			++found;
			const auto* property = LightingPropertyOf(shape);
			log::debug("towards the sun: '{}' {:.0f} away, middle ({:.0f}, {:.0f}, {:.0f}) radius {:.0f}, distant {}, lets the sun pass {}, blended {}, cut out {}, flags {:#x}",
				shape.name.c_str() ? shape.name.c_str() : "", *distance, bounds.center.x, bounds.center.y, bounds.center.z, bounds.radius,
				property && IsDistantLod(*property), entry.look.passesSunlight, entry.look.alpha.blend, entry.look.alpha.test, property ? property->flags.underlying() : 0);
		}
		log::debug("towards the sun ({:.2f}, {:.2f}, {:.2f}) from ({:.0f}, {:.0f}, {:.0f}): {} shapes of {}", towardsSun.x, towardsSun.y, towardsSun.z,
			eye_.x, eye_.y, eye_.z, found, shapes_.size());
	}

	void ShapeTracker::ReportGlow(const RE::BSTriShape& shape, const RE::BSLightingShaderProperty& property) const
	{
		if (!settings_.verboseLog || !property.flags.any(Flag::kOwnEmit, Flag::kExternalEmittance) || !property.emissiveColor)
			return;
		const auto& color = *property.emissiveColor;
		const auto& center = shape.worldBound.center;
		log::debug("glowing: '{}' at ({:.0f}, {:.0f}, {:.0f}), {:.2f} of ({:.2f}, {:.2f}, {:.2f}), own {}, external {}", shape.name.c_str() ? shape.name.c_str() : "",
			center.x, center.y, center.z, property.emissiveMult, color.red, color.green, color.blue, property.flags.any(Flag::kOwnEmit),
			property.flags.any(Flag::kExternalEmittance));
	}

	MaterialRef ShapeTracker::MaterialFor(const RE::BSLightingShaderProperty& property, const std::optional<LaidOn>& laidOn, float litShare, DecodedMesh& mesh,
		std::span<const std::uint32_t> indices)
	{
		const auto& material = *MaterialOf(property);
		if (!IsTerrain(material) || mesh.terrainWeights.empty())
			return materials_.For(property, material, laidOn, litShare, { mesh.vertices, indices });
		const auto layers = LayersToBlend(mesh.terrainWeights);
		StoreWeights(layers, mesh.terrainWeights, mesh.vertices);
		return materials_.ForTerrain(static_cast<const RE::BSLightingShaderMaterialLandscape&>(material), layers);
	}

	MeshRef ShapeTracker::ShareMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces)
	{
		auto& entry = meshes_[hash];
		if (auto shared = entry.lock())
			return shared;
		auto created = runtime_.CreateMesh(hash, mesh, surfaces);
		entry = created;
		return created;
	}

	void ShapeTracker::Build(Entry& entry, RE::BSLightingShaderProperty& property)
	{
		auto&       shape = *entry.shape;
		const auto* skin = entry.skinned ? SkinOf(shape) : nullptr;
		const auto  source = skin ? SkinnedSource(*skin) : RigidSource(shape, sharedIndices_);
		const auto  laidOn = LaidOnOf(shape);

		const bool    vertexColors = settings_.vertexColors && property.flags.any(Flag::kVertexColors) && !IsTerrain(*property.material);
		entry.leafy = vertexColors && !entry.skinned && property.flags.any(Flag::kTreeAnim);
		DecodeOptions options{ .vertexColors = vertexColors, .vertexAlpha = entry.leafy || IsCovered(property) || laidOn || UsesVertexAlpha(property),
			.hairTint = HairTintOf(*MaterialOf(property)), .tiling = TilingOf(*MaterialOf(property)) };
		entry.tiling = options.tiling;
		if (options.tiling != Tiling{}) {
			log::debug("tiling of '{}': {:.2f} x {:.2f}, shifted by ({:.2f}, {:.2f}){}", shape.name.c_str() ? shape.name.c_str() : "",
				options.tiling.repeats[0], options.tiling.repeats[1], options.tiling.offset[0], options.tiling.offset[1], entry.scrolls ? ", moving" : "");
		}

		DecodedMesh   mesh;
		std::uint64_t positionsHash = 0;
		auto*         dynamic = shape.AsDynamicTriShape();
		if (dynamic) {
			const LockedPositions positions(*dynamic);
			options.separatePositions = positions.Values();
			positionsHash = HashBytes(options.separatePositions.data(), options.separatePositions.size_bytes());
			mesh = DecodeVertices(source.vertices, source.vertexCount, source.descriptor, options);
		} else {
			mesh = DecodeVertices(source.vertices, source.vertexCount, source.descriptor, options);
		}

		std::vector<std::uint32_t> indices;
		for (const auto triangles : source.triangles)
			AppendTriangles(triangles, mesh.vertices.size(), indices);
		if (property.flags.any(Flag::kLODLandscape)) {
			FillMissingNormals(mesh.vertices, indices);
			SinkCoveredLand(mesh, indices, game::ToGameTransform(shape.world), detailed_);
		}
		if (indices.empty())
			return;
		FillMissingNormals(mesh.vertices, indices);

		std::vector<Surface> surfaces;
		auto                 material = MaterialFor(property, laidOn, HoldsLamp(shape) ? kLitByOwnLamp : 1.0f, mesh, indices);
		surfaces.push_back({ std::move(indices), std::move(material) });
		ReportGlow(shape, property);
		entry.look = LookOf(shape, property, vertexColors || options.hairTint);
		if (entry.scrolls && !dynamic) {
			auto untiled = DecodeVertices(source.vertices, source.vertexCount, source.descriptor, { .vertexColors = false }).vertices;
			const auto hash = MixHash(ContentHash(mesh, surfaces), nextUniqueMesh_++);
			entry.mesh = runtime_.CreateMesh(hash, mesh, surfaces);
			if (entry.mesh)
				entry.scrolling = std::make_unique<LiveMesh>(std::move(untiled), std::move(mesh), std::move(surfaces), hash, nextUniqueMesh_);
			return;
		}
		if (!entry.skinned && !dynamic) {
			entry.mesh = ShareMesh(ContentHash(mesh, surfaces), mesh, surfaces);
			return;
		}

		// Each character deforms its own copy, so these meshes are never shared.
		const auto hash = MixHash(ContentHash(mesh, surfaces), nextUniqueMesh_++);
		entry.mesh = runtime_.CreateMesh(hash, mesh, surfaces);
		if (dynamic && entry.mesh)
			entry.face = std::make_unique<LiveFace>(std::move(mesh), std::move(surfaces), hash, positionsHash);
	}

	void ShapeTracker::BuildWater(Entry& entry, const RE::BSWaterShaderProperty& property)
	{
		auto&      shape = *entry.shape;
		const auto source = RigidSource(shape, sharedIndices_);
		auto       mesh = DecodeVertices(source.vertices, source.vertexCount, source.descriptor, { .vertexColors = false });

		std::vector<std::uint32_t> indices;
		for (const auto triangles : source.triangles)
			AppendTriangles(triangles, mesh.vertices.size(), indices);
		if (property.waterFlags.any(RE::BSWaterShaderProperty::WaterFlag::kLODWater))
			DropCovered(mesh, indices, game::ToGameTransform(shape.world), detailed_);
		if (indices.empty())
			return;
		FillMissingNormals(mesh.vertices, indices);
		MapWavesToWorld(mesh.vertices, game::ToGameTransform(shape.world));
		using WaterFlag = RE::BSWaterShaderProperty::WaterFlag;
		const bool flows = settings_.riverFlow > 0.0f && !property.waterFlags.any(WaterFlag::kLODWater) && rivers_.LayWaves(shape, mesh.vertices);
		log::debug("water at ({:.0f}, {:.0f}), flags {:#x}: {}", shape.worldBound.center.x, shape.worldBound.center.y, property.waterFlags.underlying(),
			flows ? "flows" : "stands");

		std::vector<Surface> surfaces;
		surfaces.push_back({ std::move(indices), materials_.ForWater(MaterialOf(property), flows ? kRiverSpeed * settings_.riverFlow : 0.0f) });
		entry.look = { .categories = REMIXAPI_INSTANCE_CATEGORY_BIT_ANIMATED_WATER, .doubleSided = true };
		entry.mesh = ShareMesh(ContentHash(mesh, surfaces), mesh, surfaces);
	}

	void ShapeTracker::BuildEffect(Entry& entry, const EffectSource& effect)
	{
		auto&      shape = *entry.shape;
		const auto source = RigidSource(shape, sharedIndices_);
		auto       mesh = DecodeVertices(source.vertices, source.vertexCount, source.descriptor,
			{ .vertexColors = effect.Has(Flag::kVertexColors), .vertexAlpha = effect.Has(Flag::kVertexAlpha) });

		std::vector<std::uint32_t> indices;
		for (const auto triangles : source.triangles)
			AppendTriangles(triangles, mesh.vertices.size(), indices);
		if (indices.empty())
			return;
		FillMissingNormals(mesh.vertices, indices);

		constexpr float kAboveSurface = 0.15f;
		const char*     name = shape.name.c_str() ? shape.name.c_str() : "";
		const bool      embers = IsHotSurface(name);
		if (embers)
			Lift(mesh.vertices, kAboveSurface);

		const float          red = MeanRed(mesh.vertices);
		const float          opacityLine = effect.DissolvesByPalette() ? OpacityLineOf(mesh.vertices, effect.Now()) : 1.0f;
		std::vector<Surface> surfaces;
		surfaces.push_back({ std::move(indices), embers ? materials_.ForEmbers(effect) : materials_.ForEffect(effect, red, opacityLine) });
		if (effect.Has(Flag::kGrayscaleToPaletteColor)) {
			for (auto& vertex : mesh.vertices)
				vertex.color |= 0x00FFFFFFu;
		}
		if (settings_.verboseLog) {
			const auto now = effect.Now();
			log::debug("effect '{}': picture {}, palette {}, line {:.2f}, dissolved to {:.2f}, brightness {:.2f}, lit {:.2f}, tint ({:.2f}, {:.2f}, {:.2f}), opacity {:.2f} facing, {:.2f} aside, texture at ({:.2f}, {:.2f})",
				name, game::NameOf(effect.Picture()), game::NameOf(effect.Palette()), effect.PaletteRow(red), opacityLine,
				effect.Brightness(), effect.LitShare(), now.tint.x, now.tint.y, now.tint.z, now.opacity * (now.falloff ? now.falloff->At(1.0f) : 1.0f), now.opacity * (now.falloff ? now.falloff->At(0.0f) : 1.0f), now.textureOffset[0], now.textureOffset[1]);
		}

		if (const auto* alpha = shape.GetGeometryRuntimeData().alphaProperty.get())
			entry.look.alpha = DecodeAlpha(alpha->alphaFlags, alpha->alphaThreshold);
		// The runtime would keep the holes of the texture where they were when the effect appeared.
		entry.look.categories = REMIXAPI_INSTANCE_CATEGORY_BIT_IGNORE_OPACITY_MICROMAP | CategoryOfEffect(effect, *shape.GetGeometryRuntimeData().shaderProperty);
		// The runtime does not show additive shapes in hands, but it shows solid ones.
		if (embers) {
			constexpr std::uint8_t  kFaintestEmber = 40;
			constexpr std::uint32_t kGreater = 4;
			entry.look.alpha = { .test = true, .threshold = kFaintestEmber, .compare = kGreater };
			entry.look.categories &= ~static_cast<remixapi_InstanceCategoryFlags>(REMIXAPI_INSTANCE_CATEGORY_BIT_PARTICLE);
		}
		entry.look.doubleSided = true;
		entry.look.vertexColors = true;
		entry.look.vertexAlpha = true;

		// Each effect is at its own point of the animation, so these meshes are never shared.
		const auto hash = MixHash(ContentHash(mesh, surfaces), nextUniqueMesh_++);
		entry.mesh = runtime_.CreateMesh(hash, mesh, surfaces);
		if (entry.mesh) {
			auto rest = mesh.vertices;
			entry.effect = std::make_unique<LiveMesh>(std::move(rest), std::move(mesh), std::move(surfaces), hash, nextUniqueMesh_, opacityLine);
		}
	}

	void ShapeTracker::Animate(Entry& entry, const EffectSource& effect)
	{
		auto&      live = *entry.effect;
		const auto before = HashBytes(live.mesh.vertices.data(), live.mesh.vertices.size() * sizeof(SceneVertex));
		const auto eye = eye_ - entry.handsShift.value_or(Vec3{});
		auto       state = effect.Now();
		state.opacity /= live.opacityLine;
		AnimateEffect(live.rest, state, game::ToGameTransform(entry.shape->world).ApplyInverse(eye), live.mesh.vertices);
		if (HashBytes(live.mesh.vertices.data(), live.mesh.vertices.size() * sizeof(SceneVertex)) != before)
			runtime_.RefreshMesh(live.meshHash, live.mesh, live.surfaces);
	}

	bool ShapeTracker::Scrolls(const RE::BSTriShape& shape, const Tiling& now)
	{
		const auto found = shapes_.find(&shape);
		if (found == shapes_.end())
			return false;
		auto& entry = found->second;
		entry.scrolls |= entry.mesh && entry.tiling != now;
		return entry.scrolls;
	}

	void ShapeTracker::Scroll(Entry& entry, const Tiling& now)
	{
		if (!entry.scrolling || entry.tiling == now || (frame_ + entry.scrolling->turn) % FramesBetweenMoves(*entry.shape, eye_) != 0)
			return;
		auto& live = *entry.scrolling;
		LayPicture(live.rest, now, live.mesh.vertices);
		runtime_.RefreshMesh(live.meshHash, live.mesh, live.surfaces);
		entry.tiling = now;
	}

	void ShapeTracker::Release(Entry& entry)
	{
		if (entry.retained)
			runtime_.DestroyRetained(entry.retained);
		entry.retained = 0;
		entry.visible = false;
		entry.leafy = entry.fluttering = false;
		entry.face.reset();
		entry.effect.reset();
		entry.scrolling.reset();
		entry.mesh.reset();
		entry.buffers = {};
	}

	void ShapeTracker::Place(Entry& entry)
	{
		RefreshFace(entry);
		if (entry.handsShift) {
			if (entry.visible)
				runtime_.ShowRetained(entry.retained, false);
			entry.visible = false;
			handsNow_.push_back(&entry);
			return;
		}
		const auto transform = ToTraced(game::ToGameTransform(entry.shape->world));
		if (!entry.retained) {
			entry.retained = runtime_.CreateRetained(*entry.mesh, transform, entry.look);
			entry.transform = transform;
			entry.visible = true;
			return;
		}
		if (entry.transform != transform) {
			runtime_.MoveRetained(entry.retained, transform);
			entry.transform = transform;
		}
		if (!entry.visible) {
			runtime_.ShowRetained(entry.retained, true);
			entry.visible = true;
		}
	}

	void ShapeTracker::LetSunPass(Entry& entry, const RE::BSLightingShaderProperty& property)
	{
		if (settings_.distantShadows)
			return;
		const auto& bounds = entry.shape->worldBound;
		const Vec3  away = game::ToVec3(bounds.center) - eye_;
		const bool  shades = !IsDistantLod(property) && ShadesTheSun(std::sqrt(Dot(away, away)) - bounds.radius, shadowDistance_, !entry.look.passesSunlight);
		if (entry.look.passesSunlight == !shades)
			return;
		entry.look.passesSunlight = !shades;
		if (entry.retained)
			runtime_.RestyleRetained(entry.retained, *entry.mesh, entry.transform, entry.look);
	}

	void ShapeTracker::AdvanceWind()
	{
		constexpr std::chrono::duration<float> kLongestFrame{ 0.1f };
		const auto                             now = Clock::now();
		const std::chrono::duration<float>     passed = now - lastUpdate_;
		lastUpdate_ = now;
		auto* ui = RE::UI::GetSingleton();
		if (!ui || !ui->GameIsPaused())
			windTime_ += std::min(passed, kLongestFrame);
	}

	void ShapeTracker::Flutter(Entry& entry, const RE::BSLightingShaderProperty& property)
	{
		// Each fluttering tree has a shape of its own to trace, so only near ones do.
		constexpr float kFluttersWithin = 2500.0f;
		auto*           tree = entry.leafy && entry.visible && property.fadeNode ? property.fadeNode->AsLeafAnimNode() : nullptr;
		if (!tree)
			return;
		const auto& leaves = tree->GetLeafAnimRuntimeData();
		const Vec3  away = game::ToVec3(entry.shape->world.translate) - eye_;
		if (!entry.fluttering)
			entry.leafStart = leaves.runningTime - windTime_.count();
		auto        flutter = FlutterOf({ leaves.leafAmplitudeRefr, leaves.leafFrequency, entry.leafStart + windTime_.count(), windMagnitude_ });
		flutter.width *= settings_.treeWind * FadeToStill(std::sqrt(Dot(away, away)), kFluttersWithin);
		// Leaves that just came to a rest are told so once.
		if (flutter.width > 0.0f || entry.fluttering)
			runtime_.FlutterRetained(entry.retained, flutter, *entry.mesh, entry.transform, entry.look);
		if (flutter.width > 0.0f && !entry.fluttering)
			log::debug("leaves of '{}' flutter by {:.2f}, frequency {:.2f}, timer {:.2f}, wind {:.2f}", entry.shape->name.c_str(), flutter.width,
				leaves.leafFrequency, leaves.runningTime, windMagnitude_);
		entry.fluttering = flutter.width > 0.0f;
	}

	void ShapeTracker::RefreshFace(Entry& entry)
	{
		auto* dynamic = entry.face ? entry.shape->AsDynamicTriShape() : nullptr;
		if (!dynamic)
			return;
		auto& face = *entry.face;

		const LockedPositions locked(*dynamic);
		const auto            positions = locked.Values();
		const auto            hash = HashBytes(positions.data(), positions.size_bytes());
		if (hash == face.positionsHash || positions.size() < face.mesh.vertices.size() * 4)
			return;

		for (std::size_t i = 0; i < face.mesh.vertices.size(); ++i)
			std::copy_n(positions.data() + i * 4, 3, face.mesh.vertices[i].position);
		face.positionsHash = hash;
		runtime_.RefreshMesh(face.meshHash, face.mesh, face.surfaces);
	}

	void ShapeTracker::DrawMoving(Vec3 origin)
	{
		for (auto* entry : skinnedNow_) {
			RefreshFace(*entry);
			DrawSkinned(*entry, origin - entry->handsShift.value_or(Vec3{}));
		}
		for (const auto* entry : handsNow_) {
			auto place = game::ToGameTransform(entry->shape->world);
			place.translation = place.translation + *entry->handsShift - origin;
			runtime_.Draw(*entry->mesh, ToTraced(place), LookNow(entry->look, true));
		}
	}

	void ShapeTracker::DrawSkinned(const Entry& entry, Vec3 origin)
	{
		const auto* skin = SkinOf(*entry.shape);
		if (!skin)
			return;
		const auto count = std::min<std::uint32_t>(skin->skinData->GetBoneCount(), REMIXAPI_INSTANCE_INFO_MAX_BONES_COUNT);
		pose_.assign(count, Affine{});
		for (std::uint32_t i = 0; i < count; ++i) {
			const auto* world = skin->boneWorldTransforms[i];
			if (!world)
				continue;
			auto bone = game::ToGameTransform(*world);
			bone.translation = bone.translation - origin;
			pose_[i] = ToAffine(bone * game::ToGameTransform(skin->skinData->GetBoneDataSkinToBone(i)));
		}
		runtime_.DrawSkinned(*entry.mesh, pose_, TracedAxes(), LookNow(entry.look, entry.handsShift.has_value()));
	}

	void ShapeTracker::DrawParticles(const ViewAxes& view, Vec3 origin)
	{
		particles_.BeginFrame();
		for (const auto& [system, shift] : particlesNow_)
			particles_.Draw(*system, view, origin - shift);
	}

	void ShapeTracker::HideAndForget()
	{
		copies_.HideUnseen();
		const bool sweep = frame_ % kSweepEveryFrames == 0;
		for (auto it = shapes_.begin(); it != shapes_.end();) {
			auto& entry = it->second;
			if (entry.lastSeen != frame_ && entry.visible) {
				runtime_.ShowRetained(entry.retained, false);
				entry.visible = false;
			}
			if (sweep && frame_ - entry.lastSeen > kForgetAfterFrames) {
				Release(entry);
				it = shapes_.erase(it);
			} else {
				++it;
			}
		}
		if (sweep) {
			std::erase_if(meshes_, [](const auto& mesh) { return mesh.second.expired(); });
			particles_.ForgetUnseen();
			materials_.ForgetUnused();
		}
	}
}
