#include <Windows.h>

#include "look_study.h"

namespace magnus::tools
{
	LookStudy::LookStudy()
	{
		HMODULE module = nullptr;
		if (remixapi_lib_loadRemixDllAndInitializeMinVersion(L"d3d9.dll", REMIXAPI_VERSION_BASELINE, &api_, &module, nullptr) !=
			REMIXAPI_ERROR_CODE_SUCCESS)
			api_ = {};
	}

	void LookStudy::HoldExposure(bool hold)
	{
		api_.SetConfigVariable("rtx.autoExposure.halo.speed", hold ? "0" : "2");
	}

	void LookStudy::Apply(const Look& look)
	{
		for (const auto& [option, value] : look.settings)
			api_.SetConfigVariable(option.c_str(), value.c_str());
	}
}
