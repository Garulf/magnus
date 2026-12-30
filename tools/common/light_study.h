#pragma once

#include <remix_c.h>

#include <span>

namespace magnus::tools
{
	// One kind of light that can be taken out of the traced picture.
	struct LightSwitch
	{
		const char* name;
		const char* option;
		const char* without;
		const char* with;
	};

	std::span<const LightSwitch> LightSwitches();

	// Changes options of the runtime that already runs in this process, so that pictures of one view can be compared.
	class LightStudy
	{
	public:
		LightStudy();

		bool Ready() const { return api_.SetConfigVariable != nullptr; }
		// The camera must not adapt to the missing light.
		void HoldExposure(bool hold);
		void TakeOut(const LightSwitch& light);
		void PutBack(const LightSwitch& light);

	private:
		remixapi_Interface api_{};
	};
}
