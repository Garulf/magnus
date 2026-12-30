#include "scene/particles.h"

#include "core/hash.h"
#include "log.h"
#include "scene/game.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	namespace
	{
		using Flag = EffectSource::Flag;

		constexpr std::uint64_t kForgetAfterFrames = 300;
		constexpr float         kUsualSoftDistance = 8.0f;
		constexpr float         kLargestSoftDistance = 512.0f;

		static_assert(sizeof(SheetFrame) == sizeof(RE::NiColorA));

		std::span<const SheetFrame> FramesOf(const RE::NiPSysData& data)
		{
			const auto& arrays = data.GetParticlesRuntimeData();
			if (!arrays.subtextureOffsets)
				return {};
			return { reinterpret_cast<const SheetFrame*>(arrays.subtextureOffsets), arrays.subTextureOffsetsCount };
		}

		ParticleStyle StyleOf(const RE::NiPSysData& data, const EffectState& state)
		{
			const auto&   arrays = data.GetParticlesRuntimeData();
			ParticleStyle style;
			style.tint = { state.tint.x, state.tint.y, state.tint.z, state.opacity };
			style.aspect = arrays.aspectRatio;
			style.alongVelocity = arrays.unk88 != 0;
			if (arrays.unk89)
				style.stretch = SpeedStretch{ arrays.speedToAspectAspect1, arrays.speedToAspectSpeed2, arrays.speedToAspectAspect2 };
			style.frames = FramesOf(data);
			style.textureOffset = state.textureOffset;
			style.textureScale = state.textureScale;
			return style;
		}

		float MeanRed(std::span<const Particle> particles)
		{
			float sum = 0.0f;
			for (const auto& particle : particles)
				sum += particle.color[0];
			return particles.empty() ? 1.0f : sum / static_cast<float>(particles.size());
		}

		std::optional<bool> IsAdditive(const RE::NiParticles& system)
		{
			constexpr std::uint32_t kZero = 0;
			constexpr std::uint32_t kOne = 1;
			const auto* property = system.GetGeometryRuntimeData().alphaProperty.get();
			const auto  alpha = property ? DecodeAlpha(property->alphaFlags, property->alphaThreshold) : AlphaState{};
			// Darkening particles multiply the picture, which the runtime's particles cannot do.
			if (alpha.blend && alpha.source == kZero)
				return std::nullopt;
			return alpha.blend && alpha.destination == kOne;
		}
	}

	ParticleDrawer::ParticleDrawer(Runtime& runtime, const Settings& settings, MaterialLibrary& materials) :
		runtime_(runtime), settings_(settings), materials_(materials)
	{}

	void ParticleDrawer::BeginFrame()
	{
		++frame_;
	}

	void ParticleDrawer::Clear()
	{
		systems_.clear();
	}

	void ParticleDrawer::ForgetUnseen()
	{
		std::erase_if(systems_, [this](const auto& system) { return frame_ - system.second.lastSeen > kForgetAfterFrames; });
	}

	const ParticlePicture& ParticleDrawer::PictureOf(const RE::NiParticles& system, const EffectSource& effect, float red)
	{
		auto [found, isNew] = systems_.try_emplace(&system);
		auto& entry = found->second;
		entry.lastSeen = frame_;
		if (const auto identity = effect.Identity(); isNew || entry.identity != identity) {
			entry.identity = identity;
			entry.picture = materials_.ForParticles(effect, red);
			if (settings_.verboseLog) {
				const auto& bound = system.worldBound;
				const auto* alpha = system.GetGeometryRuntimeData().alphaProperty.get();
				log::debug("particles '{}' at ({:.0f}, {:.0f}, {:.0f}) radius {:.0f}: picture {}, palette {}, bands {}{}, brightness {:.2f}, lit {:.2f}, alpha state {:#x}, flags {:#x}",
					system.name.c_str() ? system.name.c_str() : "", bound.center.x, bound.center.y, bound.center.z, bound.radius,
					game::NameOf(effect.Picture()), game::NameOf(effect.Palette()), entry.picture.bands, entry.picture.bandsByOpacity ? " of opacity" : "", effect.Brightness(), effect.LitShare(),
					alpha ? alpha->alphaFlags : 0, system.GetGeometryRuntimeData().shaderProperty->flags.underlying());
			}
		}
		return entry.picture;
	}

	void ParticleDrawer::Gather(const RE::NiPSysData& data, const GameTransform& world, float sizeScale, Vec3 origin)
	{
		const auto& arrays = data.GetParticlesRuntimeData();
		const auto* info = data.GetPSysRuntimeData().particleInfo;
		const auto  count = std::min(arrays.numVertices, data.maxNumVertices);

		auto toOrigin = world;
		toOrigin.translation = world.translation - origin;
		auto turnOnly = world;
		turnOnly.translation = {};

		particles_.clear();
		for (std::uint16_t i = 0; i < count; ++i) {
			auto& particle = particles_.emplace_back();
			particle.position = toOrigin.Apply(game::ToVec3(arrays.positions[i]));
			particle.halfSize = (arrays.radii ? arrays.radii[i] : 1.0f) * (arrays.sizes ? arrays.sizes[i] : 1.0f) * sizeScale;
			if (arrays.color)
				particle.color = { arrays.color[i].red, arrays.color[i].green, arrays.color[i].blue, arrays.color[i].alpha };
			if (arrays.rotationAngles)
				particle.angle = arrays.rotationAngles[i];
			if (arrays.textureIndices)
				particle.frame = arrays.textureIndices[i];
			if (info) {
				particle.velocity = turnOnly.Apply(game::ToVec3(info[i].velocity));
				particle.age = info[i].lifespan > 0.0f && std::isfinite(info[i].age) ? info[i].age / info[i].lifespan : 0.0f;
			}
		}
	}

	void ParticleDrawer::Draw(RE::NiParticles& system, const ViewAxes& view, Vec3 origin)
	{
		const auto* property = EffectPropertyOf(system);
		const auto* data = system.GetParticlesRuntimeData().particleData.get();
		const auto  additive = IsAdditive(system);
		if (!property || !additive || !data || !data->GetParticlesRuntimeData().positions || data->GetParticlesRuntimeData().numVertices == 0)
			return;
		const EffectSource effect(*property);
		if (effect.Has(Flag::kRefraction))
			return;
		const auto world = game::ToGameTransform(system.world);
		Gather(*data, world, world.scale, origin);
		const auto& picture = PictureOf(system, effect, MeanRed(particles_));
		if (!picture.texture)
			return;

		const auto state = effect.Now();
		auto       style = StyleOf(*data, state);
		if (picture.bands > 1) {
			style.paletteBands = picture.bands;
			style.bandsByOpacity = picture.bandsByOpacity;
			style.colorFromPalette = effect.Has(Flag::kGrayscaleToPaletteColor);
			if (style.colorFromPalette)
				style.tint[0] = effect.PaletteRed();
		}
		vertices_.clear();
		AppendParticles(particles_, style, view, vertices_);

		const float shines = (1.0f - effect.LitShare()) * effect.Brightness();
		runtime_.DrawParticles({
			.texture = picture.texture.get(),
			.vertices = vertices_,
			.additive = *additive,
			.lit = effect.LitShare() > 0.0f,
			.emission = shines,
			.softDistance = std::clamp(effect.SoftDistance().value_or(kUsualSoftDistance), 0.0f, kLargestSoftDistance),
			.clampU = effect.ClampsU() || !style.frames.empty(),
			.clampV = effect.ClampsV() || !style.frames.empty() || picture.bands > 1,
		});
	}
}
