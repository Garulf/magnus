#pragma once

#include "remix/runtime.h"

#include <array>
#include <string>

namespace magnus
{
	// Hands the colour grade of the game's weather or room to the runtime: saturation, contrast, brightness and tint.
	class GradeBridge
	{
	public:
		explicit GradeBridge(Runtime& runtime);

		void Update();

	private:
		struct Value
		{
			const char* key;
			std::string sent{};
		};

		void Send(Value& value, std::string text);

		Runtime&             runtime_;
		std::array<Value, 4> values_{ { { "__grade.saturation" }, { "__grade.brightness" }, { "__grade.contrast" }, { "__grade.tint" } } };
	};
}
