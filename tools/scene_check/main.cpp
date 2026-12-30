// Path traces small scenes through the plugin's own runtime wrapper, without the game, and saves the pictures.
// Run it from a folder that holds the runtime (d3d11.dll, dxgi.dll, d3d9.dll and the rest).

#include "common/picture.h"
#include "core/geometry.h"
#include "core/hash.h"
#include "core/lighting.h"
#include "remix/runtime.h"
#include "scene/texture_bake.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include <Windows.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

using namespace magnus;
using Microsoft::WRL::ComPtr;

namespace
{
	constexpr UINT kWidth = 960;
	constexpr UINT kHeight = 540;
	constexpr int  kFramesPerScene = 150;

	// On its first start the runtime compiles its shaders for minutes and shows a black picture meanwhile.
	constexpr auto  kWarmUpLimit = std::chrono::minutes(5);
	constexpr float kVisible = 1.0f;

	// Far from the world's origin, where a missing render origin would show as jitter or an empty picture.
	constexpr Vec3 kPlace{ 100'000.0f, -50'000.0f, 3'000.0f };

	struct Window
	{
		HWND                      handle{ nullptr };
		ComPtr<ID3D11Device>      device;
		ComPtr<ID3D11DeviceContext> context;
		ComPtr<IDXGISwapChain>    swapChain;

		bool Open()
		{
			WNDCLASSW type{};
			type.lpfnWndProc = DefWindowProcW;
			type.hInstance = GetModuleHandleW(nullptr);
			type.lpszClassName = L"MagnusSceneCheck";
			RegisterClassW(&type);
			handle = CreateWindowW(type.lpszClassName, L"Magnus scene check", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, kWidth, kHeight,
				nullptr, nullptr, type.hInstance, nullptr);

			DXGI_SWAP_CHAIN_DESC description{};
			description.BufferDesc = { kWidth, kHeight, { 60, 1 }, DXGI_FORMAT_R8G8B8A8_UNORM };
			description.SampleDesc.Count = 1;
			description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
			description.BufferCount = 1;
			description.OutputWindow = handle;
			description.Windowed = TRUE;
			return SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
				&description, &swapChain, &device, nullptr, &context));
		}

		ComPtr<ID3D11Texture2D> BackBuffer() const
		{
			ComPtr<ID3D11Texture2D> buffer;
			swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer));
			return buffer;
		}

		// Four pixels wide, so that a stretched or mirrored texture is easy to see: one bright corner per tile.
		ComPtr<ID3D11Texture2D> MakeTiles() const
		{
			constexpr UINT             kSize = 64;
			std::vector<std::uint32_t> pixels(kSize * kSize);
			for (UINT y = 0; y < kSize; ++y) {
				for (UINT x = 0; x < kSize; ++x)
					pixels[y * kSize + x] = x < kSize / 4 && y < kSize / 4 ? 0xFF40E0FFu : (x / 32 + y / 32) % 2 ? 0xFFB0B0B0u : 0xFF808080u;
			}
			const D3D11_TEXTURE2D_DESC   description{ kSize, kSize, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
			const D3D11_SUBRESOURCE_DATA data{ pixels.data(), kSize * 4, 0 };
			ComPtr<ID3D11Texture2D>      texture;
			device->CreateTexture2D(&description, &data, &texture);
			return texture;
		}

		// One colour in a compressed format, with every level a game texture has.
		ComPtr<ID3D11Texture2D> MakeCompressed(UINT size, std::uint16_t color565) const
		{
			const std::uint64_t                 block = color565 | std::uint64_t{ color565 } << 16;
			const std::vector<std::uint64_t>    blocks(std::size_t{ size / 4 } * (size / 4), block);
			std::vector<D3D11_SUBRESOURCE_DATA> levels;
			for (UINT edge = size; edge >= 4; edge /= 2)
				levels.push_back({ blocks.data(), edge / 4 * 8, 0 });
			const D3D11_TEXTURE2D_DESC description{ size, size, static_cast<UINT>(levels.size()), 1, DXGI_FORMAT_BC1_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
				D3D11_BIND_SHADER_RESOURCE, 0, 0 };
			ComPtr<ID3D11Texture2D> texture;
			device->CreateTexture2D(&description, levels.data(), &texture);
			return texture;
		}

		ComPtr<ID3D11ShaderResourceView> ViewOf(ID3D11Texture2D* texture) const
		{
			ComPtr<ID3D11ShaderResourceView> view;
			device->CreateShaderResourceView(texture, nullptr, &view);
			return view;
		}

		float Save(const std::string& path) const { return tools::SavePicture(BackBuffer().Get(), path); }
	};

	std::uint32_t Rgb(unsigned r, unsigned g, unsigned b) { return 0xFF000000u | r << 16 | g << 8 | b; }

	// A box in the game's axes with the game's counterclockwise front faces, or its inside for a room.
	struct Box
	{
		DecodedMesh                mesh;
		std::vector<std::uint32_t> indices;
	};

	Box MakeBox(Vec3 half, std::uint32_t color, bool inside)
	{
		constexpr std::array<Vec3, 6> normals{ { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } } };
		Box                           box;
		std::vector<std::uint16_t>    source;
		for (const Vec3 n : normals) {
			const Vec3 u = n.z != 0.0f ? Vec3{ 1, 0, 0 } : Vec3{ 0, 0, 1 };
			const Vec3 v = Cross(n, u);
			const auto first = static_cast<std::uint16_t>(box.mesh.vertices.size());
			for (const auto& [a, b] : { std::pair{ -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } }) {
				const Vec3  p = n + u * a + v * b;
				const Vec3  facing = n * (inside ? -1.0f : 1.0f);
				SceneVertex vertex{ { p.x * half.x, p.y * half.y, p.z * half.z }, { facing.x, facing.y, facing.z }, { a * 2, b * 2 }, color, {} };
				box.mesh.vertices.push_back(vertex);
			}
			for (const auto& corner : inside ? std::array{ 0, 2, 1, 0, 3, 2 } : std::array{ 0, 1, 2, 0, 2, 3 })
				source.push_back(static_cast<std::uint16_t>(first + corner));
		}
		AppendTriangles(source, box.mesh.vertices.size(), box.indices);
		return box;
	}

	GameTransform At(Vec3 offset)
	{
		GameTransform transform;
		transform.translation = kPlace + offset;
		return transform;
	}

	// The matrix of a game camera: forward, up and right in its columns.
	GameTransform LookAt(Vec3 eye, Vec3 target)
	{
		const Vec3    forward = Normalize(target - eye, { 0, 1, 0 });
		const Vec3    right = Normalize(Cross(forward, { 0, 0, 1 }), { 1, 0, 0 });
		const Vec3    up = Cross(right, forward);
		GameTransform out;
		const Vec3    columns[]{ forward, up, right };
		for (int c = 0; c < 3; ++c) {
			out.rotation[0][c] = columns[c].x;
			out.rotation[1][c] = columns[c].y;
			out.rotation[2][c] = columns[c].z;
		}
		out.translation = kPlace + eye;
		return out;
	}

	class Stage
	{
	public:
		Stage(Runtime& runtime, const Window& window) :
			runtime_(runtime), window_(window)
		{
			MaterialDescription description;
			const auto          tiles = window.MakeTiles();
			description.albedo = runtime.ImportTexture(tiles.Get(), HashText("tiles"), TextureUse::kColor, 0);
			spdlog::info("texture import: {}", description.albedo ? "ok" : "FAILED");
			material_ = runtime.CreateMaterial(std::move(description));
			spdlog::info("material: {}", material_ ? "ok" : "FAILED");
		}
		~Stage() { Clear(); }

		void Clear()
		{
			for (const auto handle : retained_)
				runtime_.DestroyRetained(handle);
			retained_.clear();
			meshes_.clear();
			bent_.reset();
		}

		void AddBox(Vec3 half, Vec3 offset, std::uint32_t color, bool inside = false, MaterialRef material = nullptr)
		{
			auto       box = MakeBox(half, color, inside);
			const auto mesh = Create(box, material ? material : material_);
			if (!mesh)
				return;
			meshes_.push_back(mesh);
			retained_.push_back(runtime_.CreateRetained(*mesh, ToTraced(At(offset)), { .vertexColors = true }));
			if (!retained_.back())
				spdlog::error("a retained instance FAILED");
		}

		// Two rows of blades from west to east. The near one leans in the wind, the far one stands still.
		void AddBlades(const GrassLean& lean)
		{
			constexpr int kBlades = 24;
			auto          box = MakeBox({ 6, 6, 60 }, Rgb(90, 200, 60), false);
			const auto    mesh = Create(box, material_);
			if (!mesh)
				return;
			meshes_.push_back(mesh);
			std::vector<Affine> copies;
			for (int i = 0; i < kBlades; ++i)
				copies.push_back({ { { 1, 0, 0, (i - kBlades / 2) * 40.0f }, { 0, 1, 0, 0 }, { 0, 0, 1, 60 } } });
			for (const float north : { 0.0f, 400.0f }) {
				const auto world = At({ 0, north, 0 });
				retained_.push_back(runtime_.CreateRetained(*mesh, ToTraced(world), { .vertexColors = true }, copies));
				if (north > 0.0f)
					continue;
				GrassLean here = lean;
				here.waveStart = world.translation.x + world.translation.y;
				runtime_.LeanRetained(retained_.back(), here, *mesh, ToTraced(world), { .vertexColors = true }, copies);
			}
		}

		// A post whose upper bone leans towards the east.
		void AddBentPost(Vec3 half, Vec3 offset, std::uint32_t color)
		{
			auto box = MakeBox(half, color, false);
			for (const auto& vertex : box.mesh.vertices) {
				const std::uint32_t bone = vertex.position[2] > 0.0f ? 1 : 0;
				box.mesh.boneIndices.insert(box.mesh.boneIndices.end(), { bone, 0, 0, 0 });
				box.mesh.boneWeights.insert(box.mesh.boneWeights.end(), { 1, 0, 0, 0 });
			}
			bent_ = Create(box, material_);
			bones_[0] = At(offset);
			bones_[1] = At(offset + Vec3{ half.z, 0, 0 });
		}

		// Returns the mean brightness of the last frame.
		float Run(const std::string& name, const GameTransform& camera, const SphereEmitter* lamp, Vec3 lampOffset)
		{
			RenderOrigin         origin;
			remixapi_LightHandle light = nullptr;
			const Vec3           base = origin.Follow(camera.translation);
			const Vec3           lampPosition = ToTraced(kPlace + lampOffset - base);
			if (lamp)
				light = runtime_.CreateLight(HashText(name), lampPosition, *lamp);

			Camera view;
			view.position = ToTraced(camera.translation - base);
			view.forward = ToTraced(camera.Column(0));
			view.up = ToTraced(camera.Column(1));
			view.right = ToTraced(camera.Column(2));
			view.verticalFov = 60.0f;
			view.aspect = static_cast<float>(kWidth) / kHeight;
			view.nearPlane = 5.0f;
			view.farPlane = 100'000.0f;

			const auto drawFrame = [&] {
				MSG message;
				while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
					DispatchMessageW(&message);

				runtime_.DrawRetained(ToTraced(base));
				runtime_.SetCamera(view);
				if (bent_) {
					std::array<Affine, 2> pose;
					for (std::size_t i = 0; i < pose.size(); ++i) {
						auto bone = bones_[i];
						bone.translation = bone.translation - base;
						pose[i] = ToAffine(bone);
					}
					runtime_.DrawSkinned(*bent_, pose, TracedAxes(), { .vertexColors = true });
				}
				if (light)
					runtime_.DrawLight(light);
				if (!runtime_.Render(window_.BackBuffer().Get(), true) && !std::exchange(renderFailed_, true))
					spdlog::error("{}: render FAILED", name);
			};
			const auto drawAndPresent = [&](int frames) {
				for (int i = 0; i < frames; ++i) {
					drawFrame();
					window_.swapChain->Present(0, 0);
				}
			};

			if (!warm_)
				WarmUp(name, drawFrame);
			drawAndPresent(kFramesPerScene);
			drawFrame();
			const float brightness = window_.Save(name + ".bmp");
			window_.swapChain->Present(0, 0);
			if (light)
				runtime_.DestroyLight(light);
			spdlog::info("{}: mean brightness {:.2f}", name, brightness);
			return brightness;
		}

	private:
		template <class DrawFrame>
		void WarmUp(const std::string& name, const DrawFrame& drawFrame)
		{
			const auto start = std::chrono::steady_clock::now();
			while (!warm_ && std::chrono::steady_clock::now() - start < kWarmUpLimit) {
				for (int i = 0; i < 60; ++i) {
					drawFrame();
					if (i == 0)
						warm_ = window_.Save(name + "_warm_up.bmp") > kVisible;
					window_.swapChain->Present(0, 0);
				}
			}
			spdlog::info("warm-up: {} after {} s", warm_ ? "picture" : "still black",
				std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count());
		}

		MeshRef Create(const Box& box, const MaterialRef& material)
		{
			const Surface surface{ box.indices, material };
			const auto    mesh = runtime_.CreateMesh(MixHash(HashText("box"), ++created_), box.mesh, { &surface, 1 });
			if (!mesh)
				spdlog::error("a mesh FAILED");
			return mesh;
		}

		Runtime&                             runtime_;
		const Window&                        window_;
		MaterialRef                          material_;
		std::vector<MeshRef>                 meshes_;
		std::vector<Runtime::RetainedHandle> retained_;
		MeshRef                              bent_;
		std::array<GameTransform, 2>         bones_;
		std::uint64_t                        created_{ 0 };
		bool                                 warm_{ false };
		bool                                 renderFailed_{ false };
	};

	void SetSun(Runtime& runtime, Vec3 toSun)
	{
		const auto angles = SkyAnglesFrom(toSun, 0.0f);
		runtime.SetOption("rtx.atmosphere.sunElevation", angles.elevationDegrees);
		runtime.SetOption("rtx.atmosphere.sunRotation", angles.rotationDegrees);
	}

	// Seen from the south: red stands in the east (right), green in the north (far), the blue post leans right.
	// The sun is in the east, so shadows fall to the left.
	void Outdoors(Runtime& runtime, Stage& stage)
	{
		runtime.SetGameValue("__sky.interior", "0");
		runtime.SetOption("rtx.weather.preset", "Clear");
		SetSun(runtime, { 1.0f, 0.0f, 0.8f });
		stage.AddBox({ 2000, 2000, 10 }, { 0, 0, -10 }, Rgb(255, 255, 255));
		stage.AddBox({ 60, 60, 60 }, { 300, 0, 60 }, Rgb(255, 40, 40));
		stage.AddBox({ 60, 60, 60 }, { 0, 500, 60 }, Rgb(40, 255, 40));
		stage.AddBentPost({ 30, 30, 100 }, { -250, 0, 100 }, Rgb(60, 60, 255));
		stage.Run("outdoors", LookAt({ 0, -700, 350 }, { 0, 100, 40 }), nullptr, {});
		stage.Clear();
	}

	// The skin of a body step by step, from left to right. Every box should look the same.
	void Skin(Runtime& runtime, const Window& window, Stage& stage)
	{
		constexpr std::uint16_t kSkinColor = 0x9B4A;
		constexpr std::uint16_t kShine = 0x2104;
		constexpr UINT          kLargest = 1024;
		TextureBaker            baker;
		const auto              large = window.MakeCompressed(2048, kSkinColor);
		const auto              little = window.MakeCompressed(256, kSkinColor);
		const auto              shine = window.MakeCompressed(1024, kShine);
		const auto              largeView = window.ViewOf(large.Get());
		const auto              littleView = window.ViewOf(little.Get());
		const auto              shineView = window.ViewOf(shine.Get());
		const auto              paintLarge = [&] { return baker.BakeSkin(*largeView.Get(), {}); };

		std::uint64_t made = 0;
		const auto    import = [&](const ComPtr<ID3D11Texture2D>& picture, TextureUse use = TextureUse::kColor) {
			auto texture = picture ? runtime.ImportTexture(picture.Get(), MixHash(HashText("skin"), ++made), use, use == TextureUse::kColor ? kLargest : 0) : nullptr;
			if (!texture)
				spdlog::error("texture {} FAILED", made);
			return texture;
		};
		const auto plain = import(large);
		const auto copied = import(baker.BakePalette(*littleView.Get(), *littleView.Get(), {}));
		const auto paintedSmall = import(baker.BakeSkin(*littleView.Get(), {}));
		const auto painted = import(paintLarge());
		const auto replaced = import(paintLarge());
		runtime.ReplacePicture(*replaced, paintLarge().Get(), TextureUse::kColor, kLargest);
		const auto roughness = import(baker.BakeValues(*shineView.Get(), { 0, 0.8f, 0.3f }), TextureUse::kValues);

		const std::array<std::pair<TextureRef, TextureRef>, 7> looks{ { { plain, nullptr }, { copied, nullptr }, { paintedSmall, nullptr }, { painted, nullptr },
			{ replaced, nullptr }, { plain, roughness }, { painted, roughness } } };
		runtime.SetGameValue("__sky.interior", "0");
		SetSun(runtime, { 0.3f, -1.0f, 1.0f });
		stage.AddBox({ 2000, 2000, 10 }, { 0, 0, -10 }, Rgb(255, 255, 255));
		float x = -450.0f;
		for (const auto& [albedo, roughnessMap] : looks) {
			MaterialDescription description;
			description.albedo = albedo;
			description.roughnessMap = roughnessMap;
			stage.AddBox({ 55, 55, 55 }, { x, 0, 55 }, Rgb(255, 255, 255), false, runtime.CreateMaterial(std::move(description)));
			x += 150.0f;
		}
		stage.Run("skin", LookAt({ 0, -800, 350 }, { 0, 0, 40 }), nullptr, {});
		stage.Clear();
	}

	// A morning in the game's fog: posts 50 m apart, first in clear air, then in dense air, then in the fog the plugin uses.
	void Fog(Runtime& runtime, Stage& stage)
	{
		constexpr float kPostDistance = 3500.0f;
		runtime.SetGameValue("__sky.interior", "0");
		runtime.SetOption("rtx.weather.preset", "Clear");
		SetSun(runtime, { 1.0f, 0.0f, 0.8f });
		stage.AddBox({ 40000, 40000, 10 }, { 0, 30000, -10 }, Rgb(255, 255, 255));
		for (int i = 0; i < 10; ++i)
			stage.AddBox({ 100, 100, 400 }, { i % 2 ? 300.0f + 120.0f * i : -300.0f - 120.0f * i, i * kPostDistance, 400 }, Rgb(255, 255, 255));
		const auto camera = LookAt({ 0, -700, 250 }, { 0, 1000, 250 });
		runtime.SetGameValue("__sky.settings", "aerosolDensity=base;");
		stage.Run("fog_clear", camera, nullptr, {});
		runtime.SetGameValue("__sky.settings", "fogVisibilityMeters=1140;fogTint=1.0, 0.84, 0.80;aerosolDensity=base;fogAlbedo=base;");
		stage.Run("fog_dense_air", camera, nullptr, {});
		runtime.SetGameValue("__sky.settings", "fogVisibilityMeters=0;aerosolDensity=base;");
		for (const auto& [key, value] : { std::pair{ "glowFogColor", "0.86, 0.78, 0.6" }, { "glowFogNearColor", "0.4, 0.35, 0.3" }, { "glowFogEndMeters", "700" },
				 { "glowFogPower", "0.7" }, { "glowFogMax", "0.9" }, { "glowFogCutAtMax", "True" }, { "glowFogDisplayBlend", "True" },
				 { "paletteZenith", "0.45, 0.55, 0.65" }, { "paletteMiddle", "0.8, 0.75, 0.6" }, { "paletteHorizon", "0.9, 0.8, 0.55" },
				 { "paletteClouds", "0.9, 0.7, 0.5" }, { "paletteHaze", "0.86, 0.78, 0.6" }, { "paletteAmount", "1" }, { "displayLimit", "0.8" } })
			runtime.SetOption((std::string("rtx.skyProvider.") + key).c_str(), value);
		stage.Run("fog_as_the_game", camera, nullptr, {});
		stage.Clear();
	}

	// Seen from the west, so that blades leaning to the north lean to the left.
	void Wind(Runtime& runtime, Stage& stage)
	{
		runtime.SetOption("rtx.windDeform.instanceShear", "True");
		runtime.SetGameValue("__sky.interior", "0");
		SetSun(runtime, { -0.6f, -0.6f, 1.0f });
		for (const float time : { 0.0f, 4.0f }) {
			stage.AddBox({ 2000, 2000, 10 }, { 0, 0, -10 }, Rgb(255, 255, 255));
			stage.AddBlades({ .bend = { 0.25f, 0.25f / 60.0f }, .strength = 60.0f, .time = time, .previousTime = time });
			stage.Run(time > 0.0f ? "wind_later" : "wind_first", LookAt({ -900, 200, 300 }, { 0, 200, 40 }), nullptr, {});
			stage.Clear();
		}
	}

	void Room(Runtime& runtime, Stage& stage)
	{
		runtime.SetGameValue("__sky.interior", "1");
		runtime.SetGameValue("__sky.settings", "sunIlluminance*=0, 0, 0;nightGainStops=0;moonlightGainStops=-16;starGainStops=-16;");
		stage.AddBox({ 300, 300, 150 }, { 0, 0, 150 }, Rgb(220, 220, 220), true);
		stage.AddBox({ 40, 40, 60 }, { 80, 60, 60 }, Rgb(255, 40, 40));
		const auto camera = LookAt({ 0, -270, 170 }, { 0, 100, 90 });
		const auto lamp = MatchSphere({ { 1.0f, 0.8f, 0.6f }, 1.0f, 500.0f }, 1.0f);
		stage.Run("room_lit", camera, &*lamp, { -150, 50, 200 });
		stage.Run("room_dark", camera, nullptr, {});
		stage.Clear();
	}
}

int main()
{
	spdlog::set_default_logger(spdlog::basic_logger_mt("check", "scene_check.log", true));
	spdlog::flush_on(spdlog::level::info);

	Window window;
	if (!window.Open()) {
		spdlog::error("no D3D11 device");
		return 1;
	}
	const auto runtime = Runtime::Attach(window.device.Get());
	if (!runtime)
		return 1;
	Stage stage(*runtime, window);
	Outdoors(*runtime, stage);
	Skin(*runtime, window, stage);
	Wind(*runtime, stage);
	Room(*runtime, stage);
	Fog(*runtime, stage);
	spdlog::info("done");
	spdlog::shutdown();
	// The runtime's threads may outlive its device, and there is nothing left to save.
	TerminateProcess(GetCurrentProcess(), 0);
}
