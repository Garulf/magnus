#include "scene/lights.h"

#include "core/hash.h"
#include "log.h"
#include "scene/game.h"

namespace magnus
{
	namespace
	{
		constexpr std::uint64_t kLightHashSeed = 0x4D41474E5553ull;

		bool Differs(const SphereEmitter& a, const SphereEmitter& b)
		{
			return a.radius != b.radius || a.radiance != b.radiance;
		}

		GameLight Describe(const RE::BSLight& light, Vec3 ambient)
		{
			const auto& data = light.light->GetLightRuntimeData();
			return { LitWith(game::ToVec3(data.diffuse), ambient), data.fade * light.lodDimmer, data.radius.x };
		}

		// Outdoors the traced sky takes the place of the game's ambient light, indoors nothing does.
		Vec3 AmbientOfRoom()
		{
			const auto* player = RE::PlayerCharacter::GetSingleton();
			const auto* cell = player ? player->GetParentCell() : nullptr;
			const auto* sky = RE::Sky::GetSingleton();
			return cell && cell->IsInteriorCell() && sky ? game::ToVec3(sky->skyColor[RE::TESWeather::ColorTypes::kAmbient]) : Vec3{};
		}
	}

	LightTracker::LightTracker(Runtime& runtime, const Settings& settings) :
		runtime_(runtime), settings_(settings)
	{}

	LightTracker::~LightTracker()
	{
		Clear();
	}

	void LightTracker::Clear()
	{
		for (const auto& [light, entry] : lights_) {
			if (entry.handle)
				runtime_.DestroyLight(entry.handle);
		}
		lights_.clear();
	}

	void LightTracker::Track(const RE::BSLight& light, Vec3 origin)
	{
		if (!light.light || !light.pointLight || light.ambientLight || game::IsHidden(*light.light))
			return;
		const auto emitter = MatchSphere(Describe(light, ambient_), intensity_);
		if (!emitter)
			return;

		const Vec3 position = ToTraced(game::ToVec3(light.light->world.translate) - origin);
		auto&      entry = lights_[light.light.get()];
		if (entry.lastSeen == frame_)
			return;

		const auto hash = MixHash(kLightHashSeed, reinterpret_cast<std::uintptr_t>(light.light.get()));
		if (!entry.handle) {
			entry.handle = runtime_.CreateLight(hash, position, *emitter);
			const auto game = Describe(light, ambient_);
			log::debug("light: colour ({:.2f}, {:.2f}, {:.2f}) fade {:.2f} radius {:.0f}", game.color.x, game.color.y, game.color.z,
				game.fade, game.radius);
		} else if (entry.position != position || Differs(entry.emitter, *emitter)) {
			runtime_.UpdateLight(entry.handle, hash, position, *emitter);
		}
		entry.position = position;
		entry.emitter = *emitter;
		entry.lastSeen = frame_;
		if (entry.handle)
			runtime_.DrawLight(entry.handle);
	}

	void LightTracker::Draw(RE::ShadowSceneNode& scene, Vec3 origin, float daylight)
	{
		++frame_;
		if (settings_.lights) {
			ambient_ = AmbientOfRoom();
			intensity_ = settings_.lightIntensity * LampGain(settings_.lightGainByDay, daylight);
			const auto& data = scene.GetRuntimeData();
			for (const auto& light : data.activeLights) {
				if (light)
					Track(*light, origin);
			}
			for (const auto& light : data.activeShadowLights) {
				if (light)
					Track(*light, origin);
			}
		}
		std::erase_if(lights_, [this](const auto& item) {
			if (item.second.lastSeen == frame_)
				return false;
			if (item.second.handle)
				runtime_.DestroyLight(item.second.handle);
			return true;
		});
	}
}
