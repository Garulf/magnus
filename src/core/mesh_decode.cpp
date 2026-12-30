#include "core/mesh_decode.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace magnus
{
	namespace
	{
		enum Attribute : unsigned
		{
			kPosition = 0,
			kTexcoord = 1,
			kNormal = 3,
			kColor = 5,
			kSkinning = 6,
			kTerrain = 7
		};

		constexpr std::size_t kPositionBytes = 12;
		constexpr std::size_t kTexcoordBytes = 4;
		constexpr std::size_t kNormalBytes = 4;
		constexpr std::size_t kColorBytes = 4;
		constexpr std::size_t kSkinningBytes = 12;
		constexpr std::size_t kTerrainBytes = 8;
		constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

		template <class T>
		T Read(const std::byte* data)
		{
			T value;
			std::memcpy(&value, data, sizeof(T));
			return value;
		}

		bool Fits(std::uint32_t offset, std::size_t size, std::uint32_t stride)
		{
			return offset == VertexLayout::kAbsent || offset + size <= stride;
		}

		bool Valid(const VertexLayout& layout, bool separatePositions)
		{
			return layout.stride != 0 && (separatePositions || layout.position != VertexLayout::kAbsent) &&
			       Fits(layout.position, kPositionBytes, layout.stride) &&
			       Fits(layout.texcoord, kTexcoordBytes, layout.stride) &&
			       Fits(layout.normal, kNormalBytes, layout.stride) &&
			       Fits(layout.color, kColorBytes, layout.stride) &&
			       Fits(layout.skinning, kSkinningBytes, layout.stride) &&
			       Fits(layout.terrain, kTerrainBytes, layout.stride);
		}

		float SignedByte(std::byte value)
		{
			return static_cast<float>(std::to_integer<int>(value)) / 127.5f - 1.0f;
		}

		void StoreFinite(float (&out)[3], const std::byte* data)
		{
			for (int axis = 0; axis < 3; ++axis) {
				const auto value = Read<float>(data + axis * sizeof(float));
				out[axis] = std::isfinite(value) ? value : 0.0f;
			}
		}

		void StoreVector(float (&out)[3], Vec3 v)
		{
			out[0] = v.x;
			out[1] = v.y;
			out[2] = v.z;
		}

		Vec3 LoadVector(const float (&in)[3])
		{
			return { in[0], in[1], in[2] };
		}

		std::uint32_t ToArgb(const std::byte* rgba, bool withAlpha)
		{
			const auto channel = [&](int i) { return std::to_integer<std::uint32_t>(rgba[i]); };
			return (withAlpha ? channel(3) : 0xFFu) << 24 | channel(0) << 16 | channel(1) << 8 | channel(2);
		}

		std::uint32_t TintHair(std::uint32_t argb, Vec3 tint)
		{
			const float share = static_cast<float>(argb >> 8 & 0xFF) / 255.0f;
			const auto  channel = [share](float value) {
				return static_cast<std::uint32_t>(std::lround(std::clamp(1.0f + (value - 1.0f) * share, 0.0f, 1.0f) * 255.0f));
			};
			return (argb & 0xFF000000u) | channel(tint.x) << 16 | channel(tint.y) << 8 | channel(tint.z);
		}

		void AppendBones(const std::byte* data, DecodedMesh& out)
		{
			float weights[kBonesPerVertex];
			float sum = 0.0f;
			for (std::size_t i = 0; i < kBonesPerVertex; ++i) {
				const float weight = HalfToFloat(Read<std::uint16_t>(data + i * 2));
				weights[i] = std::isfinite(weight) ? std::max(weight, 0.0f) : 0.0f;
				sum += weights[i];
			}
			for (std::size_t i = 0; i < kBonesPerVertex; ++i) {
				out.boneWeights.push_back(sum > 0.0f ? weights[i] / sum : (i == 0 ? 1.0f : 0.0f));
				out.boneIndices.push_back(std::to_integer<std::uint32_t>(data[8 + i]));
			}
		}
	}

	VertexLayout VertexLayout::FromDescriptor(std::uint64_t descriptor)
	{
		const auto flags = static_cast<std::uint32_t>(descriptor >> 44);
		const auto offsetOf = [&](Attribute attribute) -> std::uint32_t {
			if (!(flags & 1u << attribute))
				return kAbsent;
			return attribute == kPosition ? 0u : static_cast<std::uint32_t>(descriptor >> (4 * attribute + 2)) & 0x3Cu;
		};

		VertexLayout layout;
		layout.stride = static_cast<std::uint32_t>(descriptor & 0xF) * 4;
		layout.position = offsetOf(kPosition);
		layout.texcoord = offsetOf(kTexcoord);
		layout.normal = offsetOf(kNormal);
		layout.color = offsetOf(kColor);
		layout.skinning = offsetOf(kSkinning);
		layout.terrain = offsetOf(kTerrain);
		return layout;
	}

	float HalfToFloat(std::uint16_t half)
	{
		const std::uint32_t sign = (half & 0x8000u) << 16;
		const std::uint32_t exponent = half >> 10 & 0x1F;
		const std::uint32_t mantissa = half & 0x3FF;
		if (exponent == 0x1F)
			return std::bit_cast<float>(sign | 0x7F800000u | mantissa << 13);
		if (exponent == 0) {
			const float magnitude = static_cast<float>(mantissa) * 0x1p-24f;
			return sign ? -magnitude : magnitude;
		}
		return std::bit_cast<float>(sign | (exponent + 112) << 23 | mantissa << 13);
	}

	DecodedMesh DecodeVertices(const std::byte* data, std::size_t vertexCount, std::uint64_t descriptor,
		const DecodeOptions& options)
	{
		const auto layout = VertexLayout::FromDescriptor(descriptor);
		const bool separatePositions = !options.separatePositions.empty();
		if (!data || !Valid(layout, separatePositions))
			return {};
		if (separatePositions && options.separatePositions.size() < vertexCount * 4)
			return {};

		DecodedMesh mesh;
		mesh.vertices.resize(vertexCount);
		if (layout.skinning != VertexLayout::kAbsent) {
			mesh.boneWeights.reserve(vertexCount * kBonesPerVertex);
			mesh.boneIndices.reserve(vertexCount * kBonesPerVertex);
		}
		if (layout.terrain != VertexLayout::kAbsent)
			mesh.terrainWeights.resize(vertexCount);

		for (std::size_t i = 0; i < vertexCount; ++i) {
			const std::byte* source = data + i * layout.stride;
			SceneVertex&     vertex = mesh.vertices[i];

			StoreFinite(vertex.position, separatePositions ?
				reinterpret_cast<const std::byte*>(options.separatePositions.data() + i * 4) :
				source + layout.position);

			if (layout.texcoord != VertexLayout::kAbsent) {
				for (int axis = 0; axis < 2; ++axis) {
					const float value = HalfToFloat(Read<std::uint16_t>(source + layout.texcoord + axis * 2));
					vertex.texcoord[axis] = (std::isfinite(value) ? value : 0.0f) * options.tiling.repeats[axis] + options.tiling.offset[axis];
				}
			}
			if (layout.normal != VertexLayout::kAbsent) {
				const std::byte* n = source + layout.normal;
				StoreVector(vertex.normal, Normalize({ SignedByte(n[0]), SignedByte(n[1]), SignedByte(n[2]) }, { 0, 0, 1 }));
			}
			vertex.color = options.vertexColors && layout.color != VertexLayout::kAbsent ? ToArgb(source + layout.color, options.vertexAlpha) : kWhite;
			if (options.hairTint)
				vertex.color = TintHair(vertex.color, *options.hairTint);
			if (layout.skinning != VertexLayout::kAbsent)
				AppendBones(source + layout.skinning, mesh);
			if (layout.terrain != VertexLayout::kAbsent)
				std::memcpy(mesh.terrainWeights[i].data(), source + layout.terrain, kTerrainLayers);
		}
		return mesh;
	}

	void LayPicture(std::span<const SceneVertex> untiled, const Tiling& tiling, std::span<SceneVertex> out)
	{
		for (std::size_t i = 0; i < untiled.size(); ++i) {
			for (int axis = 0; axis < 2; ++axis)
				out[i].texcoord[axis] = untiled[i].texcoord[axis] * tiling.repeats[axis] + tiling.offset[axis];
		}
	}

	void AppendTriangles(std::span<const std::uint16_t> source, std::size_t vertexCount, std::vector<std::uint32_t>& out)
	{
		out.reserve(out.size() + source.size());
		for (std::size_t i = 0; i + 2 < source.size(); i += 3) {
			const std::uint32_t a = source[i], b = source[i + 1], c = source[i + 2];
			if (std::max({ a, b, c }) >= vertexCount || a == b || b == c || a == c)
				continue;
			out.insert(out.end(), { a, c, b });
		}
	}

	void FillMissingNormals(std::vector<SceneVertex>& vertices, std::span<const std::uint32_t> indices)
	{
		const bool present = std::ranges::any_of(vertices, [](const SceneVertex& v) {
			return v.normal[0] != 0.0f || v.normal[1] != 0.0f || v.normal[2] != 0.0f;
		});
		if (present)
			return;

		std::vector<Vec3> sums(vertices.size());
		for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
			const Vec3 a = LoadVector(vertices[indices[i]].position);
			const Vec3 b = LoadVector(vertices[indices[i + 1]].position);
			const Vec3 c = LoadVector(vertices[indices[i + 2]].position);
			// The winding is already flipped, so the second edge comes first to point outwards in game axes.
			const Vec3 areaNormal = Cross(c - a, b - a);
			for (std::size_t k = 0; k < 3; ++k)
				sums[indices[i + k]] = sums[indices[i + k]] + areaNormal;
		}
		for (std::size_t i = 0; i < vertices.size(); ++i)
			StoreVector(vertices[i].normal, Normalize(sums[i], { 0, 0, 1 }));
	}

	BlendedLayers LayersToBlend(std::span<const TerrainWeights> weights)
	{
		std::array<std::uint64_t, kTerrainLayers> totals{};
		for (const auto& vertex : weights) {
			for (std::size_t layer = 0; layer < kTerrainLayers; ++layer)
				totals[layer] += vertex[layer];
		}
		BlendedLayers layers;
		for (std::size_t layer = 0; layer < kTerrainLayers; ++layer) {
			if (totals[layer] > 0)
				layers.push_back(layer);
		}
		if (layers.size() > kMostBlendedLayers)
			layers.erase(std::ranges::min_element(layers, {}, [&](std::size_t layer) { return totals[layer]; }));
		if (layers.empty())
			layers.push_back(0);
		return layers;
	}

	void StoreWeights(const BlendedLayers& layers, std::span<const TerrainWeights> weights, std::span<SceneVertex> vertices)
	{
		constexpr std::array<unsigned, kMostBlendedLayers - 1> kChannelShifts{ 16, 8, 0, 24 };
		for (std::size_t i = 0; i < std::min(weights.size(), vertices.size()); ++i) {
			std::uint32_t sum = 0;
			for (const auto layer : layers)
				sum += weights[i][layer];
			std::uint32_t color = 0;
			for (std::size_t above = 1; sum > 0 && above < layers.size(); ++above)
				color |= weights[i][layers[above]] * 255u / sum << kChannelShifts[above - 1];
			vertices[i].color = color;
		}
	}
}
