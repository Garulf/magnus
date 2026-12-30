// Drives the game through a fixed tour without anybody at the keyboard, saves pictures, video and frame times, then quits.
// For testing only and never part of the package. It loads no save and writes none.
// MAGNUS_CHECK_NAME names the pictures, so that a run with path tracing off can sit beside one with it on.
// MAGNUS_CHECK_TRACED=1 waits for the runtime's shaders first: until they are compiled it keeps the game's own picture.

#include <SKSE/SKSE.h>

#include <RE/B/BSVolumetricLightingRenderData.h>
#include <RE/B/bhkPickData.h>
#include <RE/B/bhkWorld.h>
#include <RE/C/Console.h>
#include <RE/I/ImageSpaceManager.h>
#include <RE/L/LoadingMenu.h>
#include <RE/M/MainMenu.h>
#include <RE/M/MessageBoxMenu.h>
#include <RE/M/Misc.h>
#include <RE/N/NiDirectionalLight.h>
#include <RE/P/PlayerCamera.h>
#include <RE/P/PlayerCharacter.h>
#include <RE/P/ProcessLists.h>
#include <RE/R/Renderer.h>
#include <RE/S/Setting.h>
#include <RE/S/Sky.h>
#include <RE/S/Sun.h>
#include <RE/T/TES.h>
#include <RE/T/TESObjectCELL.h>
#include <RE/T/TESWeather.h>
#include <RE/U/UI.h>
#include <RE/U/UIMessageQueue.h>

#include "common/look_study.h"
#include "common/picture.h"
#include "common/recorder.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include <MinHook.h>
#include <Windows.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <format>
#include <memory>
#include <mutex>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace
{
	using Clock = std::chrono::steady_clock;
	using namespace std::chrono_literals;

	constexpr auto  kMenuDelay = 5s;
	constexpr auto  kMenuLimit = 180s;
	constexpr auto  kLoadLimit = 180s;
	constexpr auto  kShaderLimit = 420s;
	constexpr auto  kProbeInterval = 5s;
	constexpr auto  kRuntimeLog = L"rtx-remix/logs/remix-dxvk.log";
	constexpr auto  kLooks = L"Data/SKSE/Plugins/MagnusLooks.txt";
	constexpr auto  kShadersReady = "[ShaderPrewarm] startup prewarm finished";

	struct Stop
	{
		std::string              name;
		std::string              travel;
		std::vector<std::string> commands;
		std::chrono::seconds     settle;
		bool                     thirdPerson{ false };
		// Films while the player turns once around.
		std::chrono::seconds     film{ 0s };
		bool                     drawn{ false };
		// Stands in front of the nearest person and looks at them, without turning.
		bool                     meet{ false };
		// Films without turning.
		bool                     still{ false };
		// Also saves pictures of the traced view in each look of this section of the file of looks.
		std::string              looks{};
		// Where the player looks at first, in degrees from north, and how far down.
		float                    heading{ 180.0f };
		float                    lowered{ 0.0f };
		// Stands before the largest light of the place and looks at it.
		bool                     warm{ false };
	};

	// The game crashes in its own renderer when coc leaves the village, with and without Magnus, so each place gets
	// a run of its own. MAGNUS_CHECK_TOUR names the place.
	const std::vector<Stop> kVillage{
		{ "village_noon", "coc Riverwood", { "tgm", "set timescale to 1", "set gamehour to 12" }, 20s, false, 15s, false, false, false, "day" },
		// Grass and leaves in the wind.
		{ "village_wind", "", {}, 5s, false, 10s, false, false, true },
		{ "village_morning", "", { "set gamehour to 8" }, 12s, false, 0s, false, false, false, "day" },
		{ "village_third_person", "", {}, 8s, true, 10s },
		{ "village_night", "", { "set gamehour to 0" }, 12s, false, 10s, false, false, false, "night" },
		// A steel sword and a torch, by day.
		{ "village_hands", "", { "set gamehour to 12", "player.additem 13989 1", "player.additem 1d4ec 1", "player.equipitem 13989", "player.equipitem 1d4ec" }, 10s, false, 10s, true, false, false, "day" },
		// Last, because the player leaves the place that the other stops share.
		{ "village_people", "", { "set gamehour to 12", "tai" }, 10s, false, 10s, false, true },
	};
	const std::vector<Stop> kInn{
		{ "inn", "coc WhiterunBanneredMare", { "tgm", "set timescale to 1", "set gamehour to 12" }, 15s, false, 15s },
		{ "inn_third_person", "", {}, 6s, true, 10s },
		{ "inn_fire", "", { "tcl" }, 10s, false, 15s, false, false, false, "room", 0.0f, 0.0f, true },
	};
	const std::vector<Stop> kRiver{
		{ "river", "coc RiverwoodBridge", { "tgm", "set timescale to 1", "set gamehour to 12" }, 15s, false, 15s, false, false, false, "day" },
		// The low sun over the water.
		{ "river_evening", "", { "set gamehour to 18.5" }, 12s, false, 15s, false, false, false, "day", 270.0f },
		// In the air before the rapids above the village.
		{ "waterfall", "", { "set gamehour to 12", "tcl", "player.setpos x 9400", "player.setpos y -51650", "player.setpos z 150" }, 15s, false, 10s, false, false, true, "", 270.0f, 12.0f },
	};
	const std::vector<Stop> kSnow{
		{ "snow", "coc DawnstarExterior01", { "tgm", "set timescale to 1", "set gamehour to 12" }, 15s, false, 15s, false, false, false, "day" },
		{ "snow_night", "", { "set gamehour to 0" }, 10s, false, 10s },
	};

	const std::vector<Stop>& StopsOf(std::string_view tour)
	{
		if (tour == "inn")
			return kInn;
		if (tour == "river")
			return kRiver;
		return tour == "snow" ? kSnow : kVillage;
	}

	// Every stop asks for it again, because the game changes its weather when the hour jumps.
	constexpr auto kClearWeather = "fw 81a";

	bool ShadersReady()
	{
		std::ifstream file(std::filesystem::path(kRuntimeLog), std::ios::binary);
		std::string   line;
		while (std::getline(file, line)) {
			if (line.contains(kShadersReady))
				return true;
		}
		return false;
	}

	void RunCommand(std::string command)
	{
		spdlog::info("console: {}", command);
		SKSE::GetTaskInterface()->AddUITask([command = std::move(command)] { RE::Console::ExecuteCommand(command.c_str()); });
	}

	bool MenuOpen(std::string_view name)
	{
		auto* ui = RE::UI::GetSingleton();
		return ui && ui->IsMenuOpen(name);
	}

	void StandBeforeNearestPerson()
	{
		constexpr float kSteps = 90.0f;
		auto*           player = RE::PlayerCharacter::GetSingleton();
		RE::Actor*      nearest = nullptr;
		for (const auto& handle : RE::ProcessLists::GetSingleton()->highActorHandles) {
			const auto actor = handle.get();
			if (!actor || actor.get() == player || actor->IsDead() || !actor->Get3D() || !actor->HasKeywordString("ActorTypeNPC"))
				continue;
			const auto away = [player](const RE::Actor& other) { return other.GetPosition().GetDistance(player->GetPosition()); };
			if (!nearest || away(*actor) < away(*nearest))
				nearest = actor.get();
		}
		if (!nearest) {
			spdlog::warn("nobody is near");
			return;
		}
		const float heading = nearest->data.angle.z;
		const auto  position = nearest->GetPosition() + RE::NiPoint3{ std::sin(heading) * kSteps, std::cos(heading) * kSteps, 0.0f };
		player->SetPosition(position, true);
		player->data.angle.z = std::fmod(heading + std::numbers::pi_v<float>, 2.0f * std::numbers::pi_v<float>);
		player->data.angle.x = 0.0f;
		spdlog::info("standing before {}", nearest->GetDisplayFullName());
	}

	void StandBeforeLargestLight()
	{
		constexpr float kSteps = 330.0f;
		constexpr float kEyes = 120.0f;
		auto*           player = RE::PlayerCharacter::GetSingleton();
		RE::NiPoint3    light;
		std::uint32_t   radius = 0;
		player->GetParentCell()->ForEachReference([&](RE::TESObjectREFR* reference) {
			const auto* base = reference->GetBaseObject();
			const auto* lamp = base ? base->As<RE::TESObjectLIGH>() : nullptr;
			if (lamp && reference->Is3DLoaded() && lamp->data.radius > radius) {
				radius = lamp->data.radius;
				light = reference->GetPosition();
			}
			return RE::BSContainer::ForEachResult::kContinue;
		});
		if (radius == 0) {
			spdlog::warn("no light is near");
			return;
		}
		auto away = player->GetPosition() - light;
		away.z = 0.0f;
		away.Unitize();
		player->SetPosition(light + away * kSteps - RE::NiPoint3{ 0.0f, 0.0f, kEyes }, true);
		player->data.angle = { 0.0f, 0.0f, std::atan2(-away.x, -away.y) };
		spdlog::info("standing before a light that reaches {}, at ({:.0f}, {:.0f}, {:.0f})", radius, light.x, light.y, light.z);
	}

	// The game's idle camera would circle the player after two minutes without a key press.
	void KeepCameraStill()
	{
		constexpr float kNever = 1.0e6f;
		if (auto* delay = RE::GetINISetting("fAutoVanityModeDelay:Camera"))
			delay->data.f = kNever;
	}

	std::string Text(const RE::NiColor& color)
	{
		return std::format("({:.2f}, {:.2f}, {:.2f})", color.red, color.green, color.blue);
	}

	// Two passes can only be compared where these lines agree.
	void LogGameLight()
	{
		using Color = RE::TESWeather::ColorTypes;
		const auto* sky = RE::Sky::GetSingleton();
		if (sky) {
			const auto color = [sky](Color::ColorType type) { return Text(sky->skyColor[type]); };
			spdlog::info("weather {:x} at {:.2f}, hour {:.2f}, fog {:.0f} to {:.0f} power {:.2f} max {:.2f}, near {}, far {}, ambient {}, sun {}",
				sky->currentWeather ? sky->currentWeather->GetFormID() : 0, sky->currentWeatherPct, sky->currentGameHour, sky->fogNear, sky->fogFar,
				sky->fogPower, sky->fogClamp, color(Color::kFogNear), color(Color::kFogFar), color(Color::kAmbient), color(Color::kSunlight));
		}
		const auto& beams = RE::BSVolumetricLightingRenderData::GetCurrentRenderData();
		spdlog::info("sunbeams: intensity {:.2f}, own colour {} by {:.2f}", beams.intensity, Text(beams.color), beams.customColor.contribution);
		if (auto* manager = RE::ImageSpaceManager::GetSingleton()) {
			const auto& image = manager->GetImageSpaceData().baseData;
			spdlog::info("picture: saturation {:.2f}, brightness {:.2f}, contrast {:.2f}, tint ({:.2f}, {:.2f}, {:.2f}) by {:.2f}, adaptation {:.2f}, white {:.2f}, sun {:.2f}, sky {:.2f}",
				image.cinematic.saturation, image.cinematic.brightness, image.cinematic.contrast, image.tint.color.red, image.tint.color.green,
				image.tint.color.blue, image.tint.amount, image.hdr.eyeAdaptStrength, image.hdr.white, image.hdr.sunlightScale, image.hdr.skyScale);
		}
	}

	// Names what stands between the sun and a place, as far as the game knows its shape.
	void LogSunBlocker(const char* place, RE::NiPoint3 from)
	{
		constexpr float kReach = 60'000.0f;
		const auto*     sky = RE::Sky::GetSingleton();
		auto*           land = RE::TES::GetSingleton();
		if (!land || !sky || !sky->sun || !sky->sun->light)
			return;
		const auto toSun = sky->sun->light->GetDirectionalLightRuntimeData().worldDir * -1.0f;
		const auto to = from + toSun * kReach;
		const auto scale = RE::bhkWorld::GetWorldScale();

		RE::bhkPickData pick;
		pick.rayInput.from = RE::hkVector4(from * scale);
		pick.rayInput.to = RE::hkVector4(to * scale);
		pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
		const auto* object = land->Pick(pick);
		if (!pick.rayOutput.HasHit()) {
			spdlog::info("sun over {}: free", place);
			return;
		}
		const auto* owner = object ? object->GetUserData() : nullptr;
		spdlog::info("sun over {}: '{}' of {:x} stands {:.0f} away", place, object ? object->name.c_str() : "?", owner ? owner->GetFormID() : 0,
			pick.rayOutput.hitFraction * kReach);
	}

	void LogSunBlockers()
	{
		const auto eyes = RE::PlayerCharacter::GetSingleton()->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, 180.0f };
		LogSunBlocker("the player", eyes);
		LogSunBlocker("the road ahead", eyes + RE::NiPoint3{ -800.0f, 0.0f, 0.0f });
		LogSunBlocker("the road behind", eyes + RE::NiPoint3{ 800.0f, 0.0f, 0.0f });
	}

	bool InWorld()
	{
		const auto* player = RE::PlayerCharacter::GetSingleton();
		return player && player->GetParentCell() && player->Get3D() && !MenuOpen(RE::LoadingMenu::MENU_NAME) &&
		       !MenuOpen(RE::MainMenu::MENU_NAME);
	}

	[[noreturn]] void Quit(std::string_view reason)
	{
		spdlog::info("end: {}", reason);
		spdlog::shutdown();
		// The runtime's threads may outlive its device, and there is nothing to save.
		TerminateProcess(GetCurrentProcess(), 0);
		std::unreachable();
	}

	class Tour
	{
	public:
		Tour(const std::vector<Stop>& stops, std::filesystem::path folder, std::string prefix, bool traced) :
			stops_(stops), folder_(std::move(folder)), prefix_(std::move(prefix)), traced_(traced), ready_(!traced)
		{}

		void OnPresent(IDXGISwapChain* swapChain)
		{
			const auto now = Clock::now();
			frameMs_.push_back(std::chrono::duration<float, std::milli>(now - lastPresent_).count());
			lastPresent_ = now;

			switch (phase_) {
			case Phase::kMenu:
				WaitForMenu(swapChain);
				break;
			case Phase::kTravel:
				WaitForWorld(swapChain);
				break;
			case Phase::kShaders:
				WaitForShaders(swapChain);
				break;
			case Phase::kSettle:
				DrawWeapon();
				if (Elapsed() >= stops_[stop_].settle)
					FinishStop(swapChain);
				break;
			case Phase::kStudy:
				Study(swapChain);
				break;
			case Phase::kFilm:
				Film(swapChain);
				break;
			}
		}

	private:
		enum class Phase
		{
			kMenu,
			kTravel,
			kShaders,
			kSettle,
			kStudy,
			kFilm
		};

		Clock::duration Elapsed() const { return Clock::now() - phaseStart_; }

		void Enter(Phase phase)
		{
			phase_ = phase;
			phaseStart_ = Clock::now();
			frameMs_.clear();
		}

		float Save(IDXGISwapChain* swapChain, std::string_view name) const
		{
			Microsoft::WRL::ComPtr<ID3D11Texture2D> buffer;
			if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer))))
				return -1.0f;
			return magnus::tools::SavePicture(buffer.Get(), (folder_ / std::format("{}_{}.bmp", prefix_, name)).string());
		}

		void GiveUp(IDXGISwapChain* swapChain, std::string_view reason) const
		{
			Save(swapChain, "gave_up");
			Quit(reason);
		}

		void CloseMessageBox()
		{
			if (!MenuOpen(RE::MessageBoxMenu::MENU_NAME) || Clock::now() - boxClosed_ < 2s)
				return;
			boxClosed_ = Clock::now();
			spdlog::warn("a message box was open and is being closed");
			SKSE::GetTaskInterface()->AddTask([] {
				RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
			});
		}

		void WaitForMenu(IDXGISwapChain* swapChain)
		{
			if (!MenuOpen(RE::MainMenu::MENU_NAME)) {
				menuSeen_ = {};
				if (Elapsed() > kMenuLimit)
					GiveUp(swapChain, "the main menu did not open");
				return;
			}
			if (menuSeen_ == Clock::time_point{}) {
				menuSeen_ = Clock::now();
				spdlog::info("main menu after {:.0f} s", std::chrono::duration<float>(Elapsed()).count());
			}
			if (Clock::now() - menuSeen_ >= kMenuDelay) {
				Save(swapChain, "main_menu");
				BeginStop();
			}
		}

		void BeginStop()
		{
			const auto& stop = stops_[stop_];
			spdlog::info("stop: {}", stop.name);
			if (stop.travel.empty()) {
				Settle();
				return;
			}
			travelledFrom_ = InWorld() ? RE::PlayerCharacter::GetSingleton()->GetParentCell() : nullptr;
			RunCommand(stop.travel);
			Enter(Phase::kTravel);
		}

		void WaitForWorld(IDXGISwapChain* swapChain)
		{
			if (InWorld() && RE::PlayerCharacter::GetSingleton()->GetParentCell() != travelledFrom_) {
				spdlog::info("arrived after {:.0f} s", std::chrono::duration<float>(Elapsed()).count());
				if (ready_)
					Settle();
				else
					Enter(Phase::kShaders);
			} else if (Elapsed() > kLoadLimit) {
				GiveUp(swapChain, "the place did not load");
			}
		}

		void WaitForShaders(IDXGISwapChain* swapChain)
		{
			CloseMessageBox();
			if (Clock::now() - lastProbe_ < kProbeInterval)
				return;
			lastProbe_ = Clock::now();
			ready_ = ShadersReady();
			if (ready_) {
				spdlog::info("shaders ready after {:.0f} s", std::chrono::duration<float>(Elapsed()).count());
				Settle();
			} else if (Elapsed() > kShaderLimit) {
				GiveUp(swapChain, "the runtime did not finish its shaders");
			}
		}

		void Settle()
		{
			const auto& stop = stops_[stop_];
			for (const auto& command : stop.commands)
				RunCommand(command);
			if (&stops_ != &kInn)
				RunCommand(kClearWeather);
			KeepCameraStill();
			SKSE::GetTaskInterface()->AddTask([thirdPerson = stop.thirdPerson] {
				auto* camera = RE::PlayerCamera::GetSingleton();
				thirdPerson ? camera->ForceThirdPerson() : camera->ForceFirstPerson();
			});
			if (stop.meet)
				SKSE::GetTaskInterface()->AddTask(StandBeforeNearestPerson);
			else if (stop.warm)
				SKSE::GetTaskInterface()->AddTask(StandBeforeLargestLight);
			else
				SKSE::GetTaskInterface()->AddTask([heading = stop.heading, lowered = stop.lowered] {
					constexpr float kRadians = std::numbers::pi_v<float> / 180.0f;
					RE::PlayerCharacter::GetSingleton()->data.angle = { lowered * kRadians, 0.0f, heading * kRadians };
				});
			drawn_ = !stop.drawn;
			Enter(Phase::kSettle);
		}

		void DrawWeapon()
		{
			if (drawn_ || Elapsed() < 3s)
				return;
			drawn_ = true;
			SKSE::GetTaskInterface()->AddTask([] { RE::PlayerCharacter::GetSingleton()->DrawWeaponMagicHands(true); });
		}

		static void LogFrameTimes(std::vector<float> times)
		{
			if (times.empty())
				return;
			std::ranges::sort(times);
			const auto at = [&times](double share) { return times[static_cast<std::size_t>(share * static_cast<double>(times.size() - 1))]; };
			spdlog::info("frame times of {} frames: median {:.1f} ms, 95% {:.1f} ms, 99% {:.1f} ms, longest {:.1f} ms, {} over 50 ms",
				times.size(), at(0.5), at(0.95), at(0.99), times.back(), std::ranges::count_if(times, [](float ms) { return ms > 50.0f; }));
		}

		void FinishStop(IDXGISwapChain* swapChain)
		{
			if (MenuOpen(RE::MessageBoxMenu::MENU_NAME) && Elapsed() < stops_[stop_].settle + 10s) {
				CloseMessageBox();
				return;
			}
			// The second half only: the first one still streams the place in.
			LogFrameTimes({ frameMs_.begin() + static_cast<std::ptrdiff_t>(frameMs_.size() / 2), frameMs_.end() });
			LogGameLight();
			if (!stops_[stop_].looks.empty())
				SKSE::GetTaskInterface()->AddTask(LogSunBlockers);
			spdlog::info("{}: mean brightness {:.1f}", stops_[stop_].name, Save(swapChain, stops_[stop_].name));
			if (traced_ && !stops_[stop_].looks.empty())
				BeginStudy(swapChain);
			else
				LeaveStill(swapChain);
		}

		void LeaveStill(IDXGISwapChain* swapChain)
		{
			if (stops_[stop_].film > 0s)
				BeginFilm(swapChain);
			else
				NextStop();
		}

		void BeginStudy(IDXGISwapChain* swapChain)
		{
			std::ifstream file{ std::filesystem::path(kLooks) };
			looks_ = magnus::tools::ReadLooks(file, stops_[stop_].looks);
			if (!study_)
				study_ = std::make_unique<magnus::tools::LookStudy>();
			if (looks_.size() < 2 || !study_->Ready()) {
				spdlog::error("no looks or no runtime, nothing to compare");
				LeaveStill(swapChain);
				return;
			}
			study_->HoldExposure(true);
			TryLook(1);
		}

		void TryLook(std::size_t look)
		{
			studied_ = look;
			study_->Apply(looks_[look]);
			Enter(Phase::kStudy);
		}

		void Study(IDXGISwapChain* swapChain)
		{
			constexpr auto kTimeToClear = 2000ms;
			if (Elapsed() < kTimeToClear)
				return;
			const auto& look = looks_[studied_];
			LogFrameTimes(frameMs_);
			spdlog::info("{} {}: mean brightness {:.1f}", stops_[stop_].name, look.name, Save(swapChain, stops_[stop_].name + "_" + look.name));
			study_->Apply(magnus::tools::Undo(look, looks_.front()));
			if (studied_ + 1 < looks_.size()) {
				TryLook(studied_ + 1);
				return;
			}
			study_->HoldExposure(false);
			LeaveStill(swapChain);
		}

		void BeginFilm(IDXGISwapChain* swapChain)
		{
			Microsoft::WRL::ComPtr<ID3D11Texture2D> buffer;
			if (SUCCEEDED(swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer))))
				recorder_ = std::make_unique<magnus::tools::Recorder>(buffer.Get(), (folder_ / std::format("{}_{}", prefix_, stops_[stop_].name)).string());
			if (!recorder_ || !recorder_->Ready()) {
				spdlog::error("{}: no video", stops_[stop_].name);
				recorder_.reset();
				NextStop();
				return;
			}
			firstHeading_ = RE::PlayerCharacter::GetSingleton()->data.angle.z;
			spdlog::info("{}: filming starts", stops_[stop_].name);
			Enter(Phase::kFilm);
		}

		void Film(IDXGISwapChain* swapChain)
		{
			const float progress = std::chrono::duration<float>(Elapsed()) / std::chrono::duration<float>(stops_[stop_].film);
			Microsoft::WRL::ComPtr<ID3D11Texture2D> buffer;
			if (progress < 1.0f && SUCCEEDED(swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer)))) {
				recorder_->Add(buffer.Get());
				if (stops_[stop_].meet || stops_[stop_].still)
					return;
				RE::PlayerCharacter::GetSingleton()->data.angle.z =
					std::fmod(firstHeading_ + progress * 2.0f * std::numbers::pi_v<float>, 2.0f * std::numbers::pi_v<float>);
				return;
			}
			spdlog::info("{}: filmed, {} frames were too fast for the recorder", stops_[stop_].name, recorder_->Dropped());
			LogFrameTimes(frameMs_);
			recorder_.reset();
			spdlog::info("{}: film saved", stops_[stop_].name);
			RE::PlayerCharacter::GetSingleton()->data.angle.z = firstHeading_;
			NextStop();
		}

		void NextStop()
		{
			if (++stop_ == stops_.size())
				Quit("done");
			BeginStop();
		}

		const std::vector<Stop>& stops_;
		std::filesystem::path   folder_;
		std::string             prefix_;
		Phase                   phase_{ Phase::kMenu };
		Clock::time_point       phaseStart_{ Clock::now() };
		Clock::time_point       lastPresent_{ Clock::now() };
		Clock::time_point       menuSeen_{};
		Clock::time_point       lastProbe_{};
		Clock::time_point       boxClosed_{};
		std::vector<float>      frameMs_;
		std::size_t             stop_{ 0 };
		const RE::TESObjectCELL* travelledFrom_{ nullptr };
		float                   firstHeading_{ 0.0f };
		bool                    drawn_{ true };
		std::unique_ptr<magnus::tools::Recorder> recorder_;
		std::unique_ptr<magnus::tools::LookStudy> study_;
		std::vector<magnus::tools::Look> looks_;
		std::size_t             studied_{ 0 };
		bool                    traced_;
		bool                    ready_;
	};

	Tour*      tour = nullptr;
	std::mutex tourMutex;

	using Present = HRESULT STDMETHODCALLTYPE(IDXGISwapChain*, UINT, UINT);
	Present* originalPresent = nullptr;

	HRESULT STDMETHODCALLTYPE OnPresent(IDXGISwapChain* swapChain, UINT interval, UINT flags)
	{
		// Loading screens may present from another thread.
		if (const std::unique_lock lock(tourMutex, std::try_to_lock); lock)
			tour->OnPresent(swapChain);
		return originalPresent(swapChain, interval, flags);
	}

	void HookPresent()
	{
		constexpr std::size_t kPresentSlot = 8;
		const auto*           renderer = RE::BSGraphics::Renderer::GetSingleton();
		auto* swapChain = renderer ? reinterpret_cast<IDXGISwapChain*>(renderer->GetRuntimeData().renderWindows[0].swapChain) : nullptr;
		if (!swapChain)
			Quit("no swap chain");
		void* target = (*reinterpret_cast<void***>(swapChain))[kPresentSlot];
		if (MH_Initialize() != MH_OK ||
			MH_CreateHook(target, reinterpret_cast<void*>(&OnPresent), reinterpret_cast<void**>(&originalPresent)) != MH_OK ||
			MH_EnableHook(target) != MH_OK)
			Quit("the present call could not be hooked");
	}

	std::string Environment(const char* name)
	{
		char       text[64]{};
		const auto length = GetEnvironmentVariableA(name, text, sizeof(text));
		return length < sizeof(text) ? text : "";
	}

	void OnMessage(SKSE::MessagingInterface::Message* message)
	{
		if (message->type != SKSE::MessagingInterface::kDataLoaded)
			return;
		spdlog::info("game data loaded");
		HookPresent();
	}
}

SKSE_PLUGIN_VERSION = []() noexcept {
	SKSE::PluginVersionData data;
	data.PluginName("MagnusGameCheck");
	data.PluginVersion({ 1, 0, 0 });
	data.UsesAddressLibrary();
	data.UsesNoStructs();
	return data;
}();

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* skse)
{
	SKSE::Init(skse);
	const auto logs = SKSE::log::log_directory();
	if (!logs)
		return false;
	const auto name = Environment("MAGNUS_CHECK_NAME");
	const auto& stops = StopsOf(Environment("MAGNUS_CHECK_TOUR"));
	const auto folder = *logs / "MagnusCheck";
	std::filesystem::create_directories(folder);
	spdlog::set_default_logger(std::make_shared<spdlog::logger>("check",
		std::make_shared<spdlog::sinks::basic_file_sink_mt>((folder / (name + ".log")).string(), true)));
	spdlog::flush_on(spdlog::level::info);
	tour = new Tour(stops, folder, name, Environment("MAGNUS_CHECK_TRACED") == "1");
	return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
