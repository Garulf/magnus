// Path traces small scenes through the plugin's own runtime wrapper, without the game, and saves the pictures.
// Run it from a folder that holds the runtime (d3d11.dll, dxgi.dll, d3d9.dll and the rest).

#include "core/geometry.h"
#include "core/hash.h"
#include "core/lighting.h"
#include "remix/runtime.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include <Windows.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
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

		// Writes a BMP and returns the mean brightness from 0 to 255.
		float Save(const std::string& path) const
		{
			const auto           source = BackBuffer();
			D3D11_TEXTURE2D_DESC description;
			source->GetDesc(&description);
			description.Usage = D3D11_USAGE_STAGING;
			description.BindFlags = 0;
			description.MiscFlags = 0;
			description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			ComPtr<ID3D11Texture2D> copy;
			if (FAILED(device->CreateTexture2D(&description, nullptr, &copy)))
				return -1.0f;
			context->CopyResource(copy.Get(), source.Get());
			D3D11_MAPPED_SUBRESOURCE mapped;
			if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return -1.0f;

			std::vector<char> pixels(std::size_t{ description.Width } * description.Height * 4);
			double            sum = 0.0;
			for (UINT y = 0; y < description.Height; ++y) {
				const auto* row = static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch;
				for (UINT x = 0; x < description.Width; ++x) {
					const auto* rgba = row + x * 4;
					auto*       bgra = pixels.data() + (y * description.Width + x) * 4;
					bgra[0] = static_cast<char>(rgba[2]);
					bgra[1] = static_cast<char>(rgba[1]);
					bgra[2] = static_cast<char>(rgba[0]);
					sum += (rgba[0] + rgba[1] + rgba[2]) / 3.0;
				}
			}
			context->Unmap(copy.Get(), 0);

			BITMAPINFOHEADER info{ sizeof(info), static_cast<LONG>(description.Width), -static_cast<LONG>(description.Height), 1, 32, BI_RGB };
			BITMAPFILEHEADER header{ 0x4D42, static_cast<DWORD>(sizeof(header) + sizeof(info) + pixels.size()), 0, 0, sizeof(header) + sizeof(info) };
			std::ofstream    file(path, std::ios::binary);
			file.write(reinterpret_cast<const char*>(&header), sizeof(header));
			file.write(reinterpret_cast<const char*>(&info), sizeof(info));
			file.write(pixels.data(), static_cast<std::streamsize>(pixels.size()));
			return static_cast<float>(sum / (description.Width * description.Height));
		}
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

		void AddBox(Vec3 half, Vec3 offset, std::uint32_t color, bool inside = false)
		{
			auto       box = MakeBox(half, color, inside);
			const auto mesh = Create(box);
			if (!mesh)
				return;
			meshes_.push_back(mesh);
			retained_.push_back(runtime_.CreateRetained(*mesh, ToTraced(At(offset)), { .vertexColors = true }));
			if (!retained_.back())
				spdlog::error("a retained instance FAILED");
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
			bent_ = Create(box);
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

		MeshRef Create(const Box& box)
		{
			const Surface surface{ box.indices, material_ };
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
		const auto angles = SunAnglesFrom(toSun, 0.0f);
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
	Room(*runtime, stage);
	spdlog::info("done");
	spdlog::shutdown();
	// The runtime's threads may outlive its device, and there is nothing left to save.
	TerminateProcess(GetCurrentProcess(), 0);
}
