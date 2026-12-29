#include "scene/grade.h"

#include "log.h"

#include "game_headers.h"

#include <RE/I/ImageSpaceManager.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace magnus
{
	namespace
	{
		float Usable(float value, float low, float high, float neutral)
		{
			return std::isfinite(value) ? std::clamp(value, low, high) : neutral;
		}
	}

	GradeBridge::GradeBridge(Runtime& runtime) :
		runtime_(runtime)
	{}

	void GradeBridge::Send(Value& value, std::string text)
	{
		if (value.sent == text)
			return;
		runtime_.SetGameValue(value.key, text.c_str());
		log::debug("{} {}", value.key, text);
		value.sent = std::move(text);
	}

	void GradeBridge::Update()
	{
		constexpr float kStrongest = 8.0f;
		auto*           manager = RE::ImageSpaceManager::GetSingleton();
		if (!manager)
			return;
		const auto& now = manager->GetImageSpaceData().baseData;
		const auto  factor = [](float value) { return std::format("{:.2f}", Usable(value, 0.0f, kStrongest, 1.0f)); };
		const auto  share = [](float value, float neutral) { return Usable(value, 0.0f, 1.0f, neutral); };
		Send(values_[0], factor(now.cinematic.saturation));
		Send(values_[1], factor(now.cinematic.brightness));
		Send(values_[2], factor(now.cinematic.contrast));
		Send(values_[3], std::format("{:.2f} {:.2f} {:.2f} {:.2f}", share(now.tint.color.red, 1.0f), share(now.tint.color.green, 1.0f),
							 share(now.tint.color.blue, 1.0f), share(now.tint.amount, 0.0f)));
	}
}
