#include "renderer.h"

#include "game_draws.h"
#include "log.h"
#include "scene/game.h"
#include "scene/roots.h"

#include <utility>

namespace magnus
{
	namespace
	{
		// Long enough for the grass and distant land of a new place to appear.
		constexpr std::uint64_t kSettledFrames = 600;

		bool AnyMenuOpen(std::initializer_list<std::string_view> names)
		{
			auto* ui = RE::UI::GetSingleton();
			return ui && std::ranges::any_of(names, [ui](std::string_view name) { return ui->IsMenuOpen(name); });
		}

		bool Loading()
		{
			return AnyMenuOpen({ RE::LoadingMenu::MENU_NAME, RE::MainMenu::MENU_NAME });
		}

		// These draw their own scene over the world.
		bool WorldCovered()
		{
			return AnyMenuOpen({ RE::MapMenu::MENU_NAME, RE::StatsMenu::MENU_NAME, RE::LockpickingMenu::MENU_NAME });
		}

		RE::NiCamera* WorldCamera()
		{
			const auto* player = RE::PlayerCharacter::GetSingleton();
			return player && player->GetParentCell() && game::WorldScene() ? RE::Main::WorldRootCamera() : nullptr;
		}

		IDXGISwapChain* SwapChain()
		{
			const auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
			return renderer ? reinterpret_cast<IDXGISwapChain*>(renderer->GetRuntimeData().renderWindows[0].swapChain) : nullptr;
		}

		Microsoft::WRL::ComPtr<ID3D11Texture2D> BackBuffer()
		{
			Microsoft::WRL::ComPtr<ID3D11Texture2D> buffer;
			if (auto* swapChain = SwapChain())
				swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer));
			return buffer;
		}

		bool InstallSkipping(ID3D11Device& device)
		{
			Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
			device.GetImmediateContext(&context);
			auto* swapChain = SwapChain();
			if (swapChain && game_draws::Install(*context.Get(), *swapChain))
				return true;
			log::warn("the game's own drawing of the world could not be hooked and goes on under the traced picture");
			return false;
		}

		// A game camera looks along its first axis, with the second up and the third to the right.
		Camera Describe(RE::NiCamera& source, Vec3 origin)
		{
			const auto  world = game::ToGameTransform(source.world);
			const auto& frustum = source.GetRuntimeData2().viewFrustum;
			const float height = frustum.fTop - frustum.fBottom;

			Camera camera;
			camera.position = ToTraced(world.translation - origin);
			camera.forward = ToTraced(world.Column(0));
			camera.up = ToTraced(world.Column(1));
			camera.right = ToTraced(world.Column(2));
			camera.verticalFov = VerticalFovDegrees(frustum.fTop, frustum.fBottom);
			camera.aspect = height > 0.0f ? (frustum.fRight - frustum.fLeft) / height : 1.0f;
			camera.nearPlane = frustum.fNear;
			camera.farPlane = frustum.fFar;
			return camera;
		}

		// The point the game sees the player's hands from. Null while it does not draw them.
		const RE::NiAVObject* HandsCamera()
		{
			const auto* camera = RE::PlayerCamera::GetSingleton();
			const auto* player = RE::PlayerCharacter::GetSingleton();
			if (!camera || !camera->IsInFirstPerson() || !camera->currentState || !player || !player->Get3D(true))
				return nullptr;
			return static_cast<const RE::FirstPersonState*>(camera->currentState.get())->firstPersonCameraObj;
		}

		Camera DescribeForHands(Camera world)
		{
			constexpr float kNearest = 1.0f;
			const auto&     views = RE::PlayerCamera::GetSingleton()->GetRuntimeData2();
			world.verticalFov = HandsFovDegrees(world.verticalFov, views.worldFOV, views.firstPersonFOV);
			world.nearPlane = kNearest;
			return world;
		}
	}

	Renderer::Session::Session(std::unique_ptr<Runtime> attached, const Settings& settings) :
		runtime(std::move(attached)), shapes(*runtime, settings), lights(*runtime, settings), sky(*runtime, settings), grade(*runtime)
	{}

	Renderer::Renderer(const Settings& settings) :
		settings_(settings)
	{}

	bool Renderer::Start()
	{
		if (attempted_)
			return session_ != nullptr;
		auto* device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
		if (!device)
			return false;

		attempted_ = true;
		if (auto runtime = Runtime::Attach(device)) {
			session_ = std::make_unique<Session>(std::move(runtime), settings_);
			skipsWorld_ = settings_.skipGameWorld && InstallSkipping(*device);
		}
		else
			log::error("path tracing is off for this session, the game keeps its own renderer");
		return session_ != nullptr;
	}

	void Renderer::LogFirstFrame(const Camera& camera, Vec3 position)
	{
		if (std::exchange(loggedFirstFrame_, true))
			return;
		log::info("first traced frame at ({:.0f}, {:.0f}, {:.0f}): {} shapes, camera forward ({:.2f}, {:.2f}, {:.2f}), up ({:.2f}, {:.2f}, {:.2f}), field of view {:.1f}, aspect {:.2f}",
			position.x, position.y, position.z, session_->shapes.Count(), camera.forward.x, camera.forward.y, camera.forward.z,
			camera.up.x, camera.up.y, camera.up.z, camera.verticalFov, camera.aspect);
	}

	void Renderer::SubmitScene(RE::NiCamera& source)
	{
		auto&       session = *session_;
		auto&       scene = *game::WorldScene();
		auto* const player = RE::PlayerCharacter::GetSingleton();
		const Vec3  origin = session.origin.Follow(game::ToVec3(source.world.translate));

		session.sky.Update();
		session.shapes.ShadeGrass(session.sky.ShareOfGrass());
		if (settings_.grade)
			session.grade.Update();
		// The game keeps the hands far from the player, for a camera of their own.
		const auto roots = SceneRoots(scene, !player->GetParentCell()->IsInteriorCell());
		if (settings_.verboseLog && session.framesInPlace++ == kSettledFrames)
			LogRoots(roots);
		session.shapes.Update(roots, player->Get3D(true), game::ToVec3(source.world.translate));
		if (const auto towardsSun = session.sky.TowardsSun())
			session.shapes.LogSunBlockers(*towardsSun);
		const auto* hands = settings_.hands ? HandsCamera() : nullptr;
		if (hands)
			session.shapes.AddHands(*player->Get3D(true), game::ToVec3(source.world.translate) - game::ToVec3(hands->world.translate));

		session.runtime->DrawRetained(ToTraced(origin));
		const auto camera = Describe(source, origin);
		session.runtime->SetCamera(camera);
		if (hands)
			session.runtime->SetCamera(DescribeForHands(camera), CameraOf::kHands);
		session.shapes.DrawMoving(origin);
		const auto view = game::ToGameTransform(source.world);
		session.shapes.DrawParticles({ view.Column(0), view.Column(1), view.Column(2) }, origin);
		session.lights.Draw(scene, origin, session.sky.Daylight());
		LogFirstFrame(camera, game::ToVec3(source.world.translate));
	}

	void Renderer::OnInterfaceDraw()
	{
		game_draws::DrawAll();
		if (!Start())
			return;
		const auto target = BackBuffer();
		if (!target)
			return;

		if (Loading()) {
			session_->shapes.Clear();
			session_->lights.Clear();
			session_->framesInPlace = 0;
		}
		auto*      camera = Loading() || WorldCovered() ? nullptr : WorldCamera();
		const bool trace = camera != nullptr;
		if (trace)
			SubmitScene(*camera);
		const bool rendered = session_->runtime->Render(target.Get(), trace);
		if (!rendered && !std::exchange(loggedFailure_, true))
			log::warn("the runtime could not render into the game's back buffer");
		if (skipsWorld_ && trace && rendered)
			game_draws::SkipWorldAfterThisPicture();
	}
}
