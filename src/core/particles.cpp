#include "core/particles.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace magnus
{
	namespace
	{
		constexpr float kFaintestShown = 0.05f;
		constexpr float kFarthest = 1e6f;
		constexpr float kLargestHalf = 4096.0f;
		constexpr float kNarrowest = 1.0f / 16.0f;
		constexpr float kWidest = 16.0f;
		// Keeps texture filtering inside one band.
		constexpr float kBandMargin = 0.002f;

		bool Usable(const Particle& particle)
		{
			const auto near = [](float v) { return std::abs(v) <= kFarthest; };
			return near(particle.position.x) && near(particle.position.y) && near(particle.position.z) &&
			       particle.halfSize > 0.0f && particle.halfSize <= kLargestHalf;
		}

		std::uint32_t ToByte(float value)
		{
			return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
		}

		float AspectOf(const Particle& particle, const ParticleStyle& style)
		{
			float aspect = style.aspect;
			if (style.stretch && style.stretch->fastSpeed != style.stretch->slowSpeed) {
				const auto& stretch = *style.stretch;
				const float speed = std::sqrt(Dot(particle.velocity, particle.velocity));
				const float share = std::clamp((speed - stretch.slowSpeed) / (stretch.fastSpeed - stretch.slowSpeed), 0.0f, 1.0f);
				aspect = std::lerp(aspect, stretch.fastAspect, share);
			}
			return std::isfinite(aspect) ? std::clamp(aspect, kNarrowest, kWidest) : 1.0f;
		}

		// The particle's own right and up, from the view's, its flight or its spin.
		std::pair<Vec3, Vec3> AxesOf(const Particle& particle, const ParticleStyle& style, const ViewAxes& view)
		{
			if (style.alongVelocity) {
				const Vec3 seen = particle.velocity - view.forward * Dot(particle.velocity, view.forward);
				const Vec3 up = Normalize(seen, view.up);
				return { Normalize(Cross(view.forward, up), view.right), up };
			}
			if (!std::isfinite(particle.angle) || particle.angle == 0.0f)
				return { view.right, view.up };
			const float cosine = std::cos(particle.angle);
			const float sine = std::sin(particle.angle);
			return { view.right * cosine + view.up * sine, view.up * cosine - view.right * sine };
		}

		SheetFrame FrameOf(const Particle& particle, const ParticleStyle& style)
		{
			const auto count = style.frames.size();
			if (count == 0)
				return { style.textureOffset[0], style.textureScale[0], style.textureOffset[1], style.textureScale[1] };
			if (particle.frame)
				return style.frames[*particle.frame < count ? *particle.frame : 0];
			const auto played = static_cast<std::size_t>(std::max(particle.age, 0.0f) * static_cast<float>(count));
			return style.frames[std::min(played, count - 1)];
		}

		float IntoBand(float v, float line, std::uint32_t bands)
		{
			const auto count = static_cast<float>(bands);
			const auto band = std::clamp(std::floor(line * count), 0.0f, count - 1.0f);
			return (band + std::clamp(v, kBandMargin, 1.0f - kBandMargin)) / count;
		}
	}

	void AppendParticles(std::span<const Particle> particles, const ParticleStyle& style, const ViewAxes& view, std::vector<ParticleVertex>& out)
	{
		static constexpr float kCorners[4][2]{ { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };

		out.reserve(out.size() + particles.size() * 4);
		for (const auto& particle : particles) {
			const float opacity = particle.color[3] * style.tint[3];
			if (!Usable(particle) || !(opacity > kFaintestShown))
				continue;

			const bool  banded = style.paletteBands > 1;
			const float red = particle.color[0] * style.tint[0];
			const bool  dissolves = banded && style.bandsByOpacity;
			const auto  shown = dissolves ? 0xFFu : ToByte(opacity);
			const auto  color = style.colorFromPalette ? 0x00FFFFFFu :
			                                             ToByte(red) << 16 | ToByte(particle.color[1] * style.tint[1]) << 8 | ToByte(particle.color[2] * style.tint[2]);
			const auto [right, up] = AxesOf(particle, style, view);
			const auto frame = FrameOf(particle, style);
			const float halfWidth = particle.halfSize * AspectOf(particle, style);
			for (const auto& corner : kCorners) {
				const Vec3  place = particle.position + right * (corner[0] * halfWidth) + up * (corner[1] * particle.halfSize);
				const float u = frame[0] + frame[1] * (corner[0] + 1.0f) / 2.0f;
				const float v = frame[2] + frame[3] * (1.0f - corner[1]) / 2.0f;
				out.push_back({ { place.x, place.y, place.z }, { u, banded ? IntoBand(v, dissolves ? opacity : red, style.paletteBands) : v }, shown << 24 | color });
			}
		}
	}
}
