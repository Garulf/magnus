#include "core/geometry.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	Vec3 Normalize(Vec3 v, Vec3 fallback)
	{
		const float lengthSquared = Dot(v, v);
		if (!std::isfinite(lengthSquared) || lengthSquared < 1e-20f)
			return fallback;
		return v * (1.0f / std::sqrt(lengthSquared));
	}

	Vec3 GameTransform::Apply(Vec3 point) const
	{
		const Vec3 p = point * scale;
		return Vec3{
			rotation[0][0] * p.x + rotation[0][1] * p.y + rotation[0][2] * p.z,
			rotation[1][0] * p.x + rotation[1][1] * p.y + rotation[1][2] * p.z,
			rotation[2][0] * p.x + rotation[2][1] * p.y + rotation[2][2] * p.z
		} + translation;
	}

	Vec3 GameTransform::ApplyInverse(Vec3 point) const
	{
		const Vec3  moved = point - translation;
		const float shrink = scale != 0.0f ? 1.0f / scale : 0.0f;
		return Vec3{ Dot(Column(0), moved), Dot(Column(1), moved), Dot(Column(2), moved) } * shrink;
	}

	Vec3 GameTransform::Column(int index) const
	{
		return { rotation[0][index], rotation[1][index], rotation[2][index] };
	}

	GameTransform operator*(const GameTransform& parent, const GameTransform& child)
	{
		GameTransform out;
		for (int r = 0; r < 3; ++r) {
			for (int c = 0; c < 3; ++c) {
				out.rotation[r][c] = 0.0f;
				for (int k = 0; k < 3; ++k)
					out.rotation[r][c] += parent.rotation[r][k] * child.rotation[k][c];
			}
		}
		out.translation = parent.Apply(child.translation);
		out.scale = parent.scale * child.scale;
		return out;
	}

	Vec3 Affine::Apply(Vec3 p) const
	{
		return {
			m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3],
			m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3],
			m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3]
		};
	}

	Affine ToAffine(const GameTransform& transform)
	{
		Affine out;
		for (int r = 0; r < 3; ++r) {
			for (int c = 0; c < 3; ++c)
				out.m[r][c] = transform.rotation[r][c] * transform.scale;
		}
		out.m[0][3] = transform.translation.x;
		out.m[1][3] = transform.translation.y;
		out.m[2][3] = transform.translation.z;
		return out;
	}

	Affine ToTraced(const GameTransform& transform)
	{
		const Affine game = ToAffine(transform);
		Affine       out;
		for (int c = 0; c < 4; ++c) {
			out.m[0][c] = game.m[1][c];
			out.m[1][c] = game.m[0][c];
			out.m[2][c] = game.m[2][c];
		}
		return out;
	}

	Affine TracedAxes()
	{
		return ToTraced(GameTransform{});
	}

	std::optional<float> MeetTriangle(Vec3 origin, Vec3 direction, Vec3 a, Vec3 b, Vec3 c)
	{
		const Vec3  ab = b - a, ac = c - a;
		const Vec3  across = Cross(direction, ac);
		const float facing = Dot(ab, across);
		if (facing == 0.0f)
			return std::nullopt;
		const Vec3  away = origin - a;
		const float u = Dot(away, across) / facing;
		const Vec3  turned = Cross(away, ab);
		const float v = Dot(direction, turned) / facing;
		const float distance = Dot(ac, turned) / facing;
		if (u < 0.0f || v < 0.0f || u + v > 1.0f || distance <= 0.0f)
			return std::nullopt;
		return distance;
	}

	bool MeetsBall(Vec3 origin, Vec3 direction, Vec3 center, float radius)
	{
		const Vec3  away = center - origin;
		const float along = std::max(Dot(away, direction) / Dot(direction, direction), 0.0f);
		const Vec3  missed = away - direction * along;
		return Dot(missed, missed) <= radius * radius;
	}

	Vec3 RenderOrigin::Follow(Vec3 camera)
	{
		const Vec3 distance = camera - origin_;
		const bool far = std::fabs(distance.x) > kStep || std::fabs(distance.y) > kStep || std::fabs(distance.z) > kStep;
		if (!placed_ || far) {
			const auto snap = [](float value) { return std::round(value / kStep) * kStep; };
			origin_ = { snap(camera.x), snap(camera.y), snap(camera.z) };
			placed_ = true;
		}
		return origin_;
	}
}
