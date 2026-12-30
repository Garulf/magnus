#include <Windows.h>

#include "common/light_study.h"

#include <array>

namespace magnus::tools
{
	namespace
	{
		constexpr const char* kAdaptationSpeed = "rtx.autoExposure.halo.speed";
		constexpr const char* kUsualSpeed = "2";

		constexpr std::array kSwitches{
			LightSwitch{ "no_sun", "rtx.compositePrimaryDirectDiffuse", "False", "True" },
			LightSwitch{ "no_sun_shine", "rtx.compositePrimaryDirectSpecular", "False", "True" },
			LightSwitch{ "no_bounce", "rtx.compositePrimaryIndirectDiffuse", "False", "True" },
			LightSwitch{ "no_bounce_shine", "rtx.compositePrimaryIndirectSpecular", "False", "True" },
			LightSwitch{ "distant_shadows", "rtx.enableDirectAlphaBlendShadows", "True", "False" },
			LightSwitch{ "no_fog", "rtx.skyProvider.glowFogMax", "0", "0.85" },
		};
	}

	std::span<const LightSwitch> LightSwitches()
	{
		return kSwitches;
	}

	LightStudy::LightStudy()
	{
		HMODULE module = nullptr;
		if (remixapi_lib_loadRemixDllAndInitializeMinVersion(L"d3d9.dll", REMIXAPI_VERSION_BASELINE, &api_, &module, nullptr) !=
			REMIXAPI_ERROR_CODE_SUCCESS)
			api_ = {};
	}

	void LightStudy::HoldExposure(bool hold)
	{
		api_.SetConfigVariable(kAdaptationSpeed, hold ? "0" : kUsualSpeed);
	}

	void LightStudy::TakeOut(const LightSwitch& light)
	{
		api_.SetConfigVariable(light.option, light.without);
	}

	void LightStudy::PutBack(const LightSwitch& light)
	{
		api_.SetConfigVariable(light.option, light.with);
	}
}
