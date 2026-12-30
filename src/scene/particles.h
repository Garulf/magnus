#pragma once

#include "core/particles.h"
#include "core/settings.h"
#include "remix/runtime.h"
#include "scene/effects.h"
#include "scene/materials.h"

#include "game_headers.h"

#include <RE/N/NiPSysData.h>
#include <RE/N/NiParticleSystem.h>

#include <unordered_map>
#include <vector>

namespace magnus
{
	// Draws the game's particles, such as smoke and sparks, as the game has moved them this frame.
	class ParticleDrawer
	{
	public:
		ParticleDrawer(Runtime& runtime, const Settings& settings, MaterialLibrary& materials);

		void BeginFrame();
		// Relative to the origin, with the camera's axes in the game's world.
		void Draw(RE::NiParticles& system, const ViewAxes& view, Vec3 origin);
		void ForgetUnseen();
		void Clear();

	private:
		struct Entry
		{
			std::uint64_t   identity{ 0 };
			std::uint64_t   lastSeen{ 0 };
			ParticlePicture picture;
		};

		const ParticlePicture& PictureOf(const RE::NiParticles& system, const EffectSource& effect, float red);
		void                   Gather(const RE::NiPSysData& data, const GameTransform& world, float sizeScale, Vec3 origin);

		Runtime&                                          runtime_;
		const Settings&                                   settings_;
		MaterialLibrary&                                  materials_;
		std::unordered_map<const RE::NiParticles*, Entry> systems_;
		std::vector<Particle>                             particles_;
		std::vector<ParticleVertex>                       vertices_;
		std::uint64_t                                     frame_{ 0 };
	};
}
