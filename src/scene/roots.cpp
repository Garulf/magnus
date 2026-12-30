#include "scene/roots.h"

#include "log.h"
#include "scene/game.h"

#include <RE/B/BSMultiStreamInstanceTriShape.h>

#include <RE/B/BGSGrassManager.h>
#include <RE/B/BGSTerrainManager.h>
#include <RE/B/BSPortalGraph.h>
#include <RE/S/SceneGraph.h>

#include <algorithm>
#include <string>

namespace magnus
{
	namespace
	{
		bool Inside(const RE::NiAVObject& object, const std::vector<RE::NiAVObject*>& roots)
		{
			for (const RE::NiAVObject* at = &object; at; at = at->parent) {
				if (std::ranges::find(roots, at) != roots.end())
					return true;
			}
			return false;
		}

		void LogBranch(RE::NiAVObject& object, int depth)
		{
			constexpr int           kDeepest = 3;
			constexpr std::uint32_t kMostChildren = 16;

			auto*       node = object.AsNode();
			const auto* name = object.name.c_str();
			const auto* type = object.GetRTTI();
			log::debug("scene: {}{} \"{}\"{}, {} children", std::string(static_cast<std::size_t>(depth) * 2, ' '), type ? type->name : "?",
				name ? name : "", game::IsHidden(object) ? ", hidden" : "", node ? node->GetChildren().size() : 0);
			if (!node || depth == kDeepest)
				return;
			std::uint32_t shown = 0;
			for (const auto& child : node->GetChildren()) {
				if (child && shown++ < kMostChildren)
					LogBranch(*child, depth + 1);
			}
		}
	}

	std::vector<RE::NiAVObject*> SceneRoots(RE::ShadowSceneNode& scene, bool outdoors)
	{
		std::vector<RE::NiAVObject*> roots;
		const auto                   add = [&roots](RE::NiAVObject* object) {
			if (object && !Inside(*object, roots))
				roots.push_back(object);
		};
		add(RE::Main::WorldRootNode());
		add(&scene);
		if (const auto* portals = scene.GetRuntimeData().portalGraph) {
			for (const auto& child : portals->alwaysRenderChildren)
				add(child.get());
		}
		if (outdoors) {
			if (const auto* grass = RE::BGSGrassManager::GetSingleton())
				add(grass->grassNode.get());
			if (const auto* world = RE::TES::GetSingleton()) {
				add(world->lodLandRoot);
				add(world->objLODWaterRoot);
			}
			add(RE::BGSTerrainManager::GetTreeNode().get());
		}
		return roots;
	}

	void LogRoots(const std::vector<RE::NiAVObject*>& roots)
	{
		for (auto* root : roots)
			LogBranch(*root, 0);
	}
}
