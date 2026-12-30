#include "scene/grade.h"

#include "core/grade.h"
#include "log.h"

#include "game_headers.h"

#include <RE/I/ImageSpaceManager.h>

#include <format>
#include <utility>

namespace magnus
{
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
		auto* manager = RE::ImageSpaceManager::GetSingleton();
		if (!manager)
			return;
		const auto& now = manager->GetImageSpaceData().baseData;
		const Grade grade = ForLinearLight({
			.saturation = now.cinematic.saturation,
			.brightness = now.cinematic.brightness,
			.contrast = now.cinematic.contrast,
			.tint = { now.tint.color.red, now.tint.color.green, now.tint.color.blue },
			.tintAmount = now.tint.amount,
		});
		Send(values_[0], std::format("{:.2f}", grade.saturation));
		Send(values_[1], std::format("{:.2f}", grade.brightness));
		Send(values_[2], std::format("{:.2f}", grade.contrast));
		Send(values_[3], std::format("{:.3f} {:.3f} {:.3f} {:.2f}", grade.tint.x, grade.tint.y, grade.tint.z, grade.tintAmount));
	}
}
