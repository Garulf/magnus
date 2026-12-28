#include "hooks.h"

#include "log.h"
#include "renderer.h"

#include <MinHook.h>

#include <exception>

namespace magnus::hooks
{
	namespace
	{
		template <class Function>
		bool Detour(REL::RelocationID id, Function* replacement, Function*& original)
		{
			auto* target = reinterpret_cast<void*>(id.address());
			return MH_CreateHook(target, reinterpret_cast<void*>(replacement), reinterpret_cast<void**>(&original)) == MH_OK &&
			       MH_EnableHook(target) == MH_OK;
		}

		// Never destroyed: at exit the runtime may be unloaded before this plugin.
		Renderer* renderer = nullptr;

		using DrawInterface = void(std::int64_t);
		DrawInterface* originalDrawInterface = nullptr;

		void OnDrawInterface(std::int64_t menus)
		{
			try {
				if (renderer)
					renderer->OnInterfaceDraw();
			} catch (const std::exception& error) {
				log::error("a frame failed, path tracing is now off: {}", error.what());
				renderer = nullptr;
			}
			originalDrawInterface(menus);
		}

		// The ambient light of the six directions, three colours each.
		struct AmbientCube
		{
			float colors[6][3];
		};
		using SetAmbient = void(AmbientCube&, RE::NiColor*, float);
		SetAmbient* originalSetAmbient = nullptr;

		void OnSetAmbient(AmbientCube&, RE::NiColor*, float)
		{
			AmbientCube dark{};
			RE::NiColor noTint{};
			originalSetAmbient(dark, &noTint, 0.0f);
		}
	}

	bool Install(const Settings& settings)
	{
		if (MH_Initialize() != MH_OK) {
			log::error("MinHook did not start");
			return false;
		}
		if (settings.enabled) {
			renderer = new Renderer(settings);
			if (!Detour(REL::RelocationID(79947, 82084), OnDrawInterface, originalDrawInterface)) {
				log::error("the interface draw could not be hooked");
				return false;
			}
		}
		if (settings.zeroRasterAmbient && !Detour(REL::RelocationID(98989, 105643), OnSetAmbient, originalSetAmbient))
			log::warn("the ambient light could not be hooked, the game's own renderer keeps it");
		return true;
	}
}
