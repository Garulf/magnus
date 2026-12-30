#pragma once

#include "looks.h"

#include <remix_c.h>

namespace magnus::tools
{
	// Changes options of the runtime that already runs in this process, so that pictures of one view can be compared.
	class LookStudy
	{
	public:
		LookStudy();

		bool Ready() const { return api_.SetConfigVariable != nullptr; }
		// The camera must not adapt to a look.
		void HoldExposure(bool hold);
		void Apply(const Look& look);

	private:
		remixapi_Interface api_{};
	};
}
