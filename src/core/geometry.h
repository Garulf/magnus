#pragma once

#include <cstdint>
#include <optional>

namespace magnus
{
	struct Vec3
	{
		float x{}, y{}, z{};

		friend constexpr Vec3 operator+(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
		friend constexpr Vec3 operator-(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
		friend constexpr Vec3 operator*(Vec3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
		friend constexpr bool operator==(Vec3, Vec3) = default;
	};

	constexpr float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	constexpr Vec3  Cross(Vec3 a, Vec3 b)
	{
		return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
	}
	Vec3 Normalize(Vec3 v, Vec3 fallback);

	// Skyrim's node transform: column vectors, so world = rotation * (local * scale) + translation.
	struct GameTransform
	{
		float rotation[3][3]{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		Vec3  translation{};
		float scale{ 1.0f };

		Vec3 Apply(Vec3 point) const;
		Vec3 ApplyInverse(Vec3 point) const;
		Vec3 Column(int index) const;
	};

	GameTransform operator*(const GameTransform& parent, const GameTransform& child);

	// Row-major 3x4 affine matrix for column vectors, the layout of remixapi_Transform.
	struct Affine
	{
		float m[3][4]{ { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };

		Vec3 Apply(Vec3 point) const;
		friend bool operator==(const Affine&, const Affine&) = default;
	};

	// The traced world is Skyrim's with X and Y swapped, as the runtime's sky and Fallout 4 RTX expect.
	constexpr Vec3 ToTraced(Vec3 v) { return { v.y, v.x, v.z }; }

	Affine ToAffine(const GameTransform& transform);
	Affine ToTraced(const GameTransform& transform);
	Affine TracedAxes();

	// How many times the direction leads from the origin to the triangle, from either side. Nothing when it misses.
	std::optional<float> MeetTriangle(Vec3 origin, Vec3 direction, Vec3 a, Vec3 b, Vec3 c);

	// Whether a ball reaches into the half line.
	bool MeetsBall(Vec3 origin, Vec3 direction, Vec3 center, float radius);

	// Nearest point of a coarse grid, so that a camera near it keeps full float precision.
	class RenderOrigin
	{
	public:
		Vec3 Follow(Vec3 camera);

	private:
		static constexpr float kStep = 4096.0f;

		Vec3 origin_{};
		bool placed_{ false };
	};
}
