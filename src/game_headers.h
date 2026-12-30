#pragma once

// Only what the plugin uses: all of RE/Skyrim.h takes several times longer to compile.
#include <SKSE/SKSE.h>

// MapMenu.h needs this one but does not include it.
#include <RE/B/BSCullingJob.h>

#include <RE/B/BGSTerrainManager.h>
#include <RE/B/BSDismemberSkinInstance.h>
#include <RE/B/BSDynamicTriShape.h>
#include <RE/B/BSEffectShaderMaterial.h>
#include <RE/B/BSEffectShaderProperty.h>
#include <RE/B/BSLight.h>
#include <RE/B/BSLightingShaderMaterialFacegen.h>
#include <RE/B/BSLightingShaderMaterialFacegenTint.h>
#include <RE/B/BSLightingShaderMaterialGlowmap.h>
#include <RE/B/BSLightingShaderMaterialLandscape.h>
#include <RE/B/BSLightingShaderProperty.h>
#include <RE/B/BSResourceNiBinaryStream.h>
#include <RE/B/BSShaderManager.h>
#include <RE/B/BSShadowLight.h>
#include <RE/B/BSSubIndexTriShape.h>
#include <RE/B/BSTriShape.h>
#include <RE/F/FirstPersonState.h>
#include <RE/G/GridCellArray.h>
#include <RE/L/LoadingMenu.h>
#include <RE/L/LockpickingMenu.h>
#include <RE/M/Main.h>
#include <RE/M/MainMenu.h>
#include <RE/M/MapMenu.h>
#include <RE/N/NiAlphaProperty.h>
#include <RE/N/NiCamera.h>
#include <RE/N/NiDirectionalLight.h>
#include <RE/N/NiLight.h>
#include <RE/N/NiRTTI.h>
#include <RE/N/NiSkinData.h>
#include <RE/N/NiSkinInstance.h>
#include <RE/N/NiSkinPartition.h>
#include <RE/N/NiSourceTexture.h>
#include <RE/N/NiSwitchNode.h>
#include <RE/P/PlayerCamera.h>
#include <RE/P/PlayerCharacter.h>
#include <RE/R/Renderer.h>
#include <RE/S/ShadowSceneNode.h>
#include <RE/S/Sky.h>
#include <RE/S/StatsMenu.h>
#include <RE/S/Sun.h>
#include <RE/T/TES.h>
#include <RE/T/TESFile.h>
#include <RE/T/TESObjectCELL.h>
#include <RE/T/TESWeather.h>
#include <RE/T/TESWorldSpace.h>
#include <RE/U/UI.h>
