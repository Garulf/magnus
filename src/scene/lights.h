#pragma once

#include "core/settings.h"
#include "remix/runtime.h"

#include "game_headers.h"

#include <unordered_map>

namespace magnus
{
	// Mirrors the game's point and spot lights. Its ambient lights and the ambient part of each light stay out:
	// in the traced picture only the sky, the lights and their bounces brighten a place.
	class LightTracker
	{
	public:
		LightTracker(Runtime& runtime, const Settings& settings);
		~LightTracker();
		LightTracker(const LightTracker&) = delete;
		LightTracker& operator=(const LightTracker&) = delete;

		void Draw(RE::ShadowSceneNode& scene, Vec3 origin, float daylight);
		void Clear();

	private:
		struct Entry
		{
			remixapi_LightHandle handle{ nullptr };
			Vec3                 position{};
			SphereEmitter        emitter{};
			std::uint64_t        lastSeen{ 0 };
		};

		void Track(const RE::BSLight& light, Vec3 origin);

		Runtime&                                         runtime_;
		const Settings&                                  settings_;
		// The game clears its lights by their reference counts, so these are only names and never keep one alive.
		std::unordered_map<const RE::NiLight*, Entry>    lights_;
		std::uint64_t                                    frame_{ 0 };
		Vec3                                             ambient_{};
		float                                            intensity_{ 1.0f };
	};
}
