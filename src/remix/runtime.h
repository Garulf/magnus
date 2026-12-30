#pragma once

#include "core/alpha_state.h"
#include "core/cover.h"
#include "core/geometry.h"
#include "core/lighting.h"
#include "core/mesh_decode.h"
#include "core/particles.h"
#include "core/water.h"
#include "core/wind.h"

#include <remix_c.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace magnus
{
	enum class TextureUse
	{
		kColor,
		kNormal,
		// One channel of plain numbers.
		kValues
	};

	class Runtime;

	// Remix resources release themselves; each one keeps alive what it was built from.
	class Texture
	{
	public:
		Texture(Runtime& runtime, remixapi_TextureHandle handle, std::uint64_t hash, Microsoft::WRL::ComPtr<ID3D11Texture2D> source,
			Microsoft::WRL::ComPtr<ID3D11Texture2D> imported);
		~Texture();
		Texture(const Texture&) = delete;
		Texture& operator=(const Texture&) = delete;

		const wchar_t* Path() const { return path_.c_str(); }
		std::uint64_t  Hash() const { return hash_; }

	private:
		friend class Runtime;

		Runtime&                                runtime_;
		remixapi_TextureHandle                  handle_;
		std::uint64_t                           hash_;
		std::wstring                            path_;
		Microsoft::WRL::ComPtr<ID3D11Texture2D> source_;
		Microsoft::WRL::ComPtr<ID3D11Texture2D> imported_;
	};
	using TextureRef = std::shared_ptr<Texture>;

	// Lies over a material as thickly as one channel of the vertex colours says: the first in red, then green, blue, alpha.
	struct Covering
	{
		TextureRef albedo;
		TextureRef normal;
	};

	// Settled on the material from above, such as moss or snow. Its pictures lie flat in the world.
	struct SettledCover
	{
		TextureRef albedo;
		// Without it the bumps of the material show through.
		TextureRef normal;
		TextureRef noise;
		Vec3       tint{ 1.0f, 1.0f, 1.0f };
		CoverRule  rule{};
		// How many times the pictures repeat for each time that the noise does.
		float pictureTiling{ 1.0f };
		float roughness{ 0.8f };
		// The alpha of the vertex colours keeps it off some parts. For distant things it makes the cover thicker instead.
		bool  heldOffByAlpha{ false };
		float thickenedByAlpha{ 0.0f };
		// The range of slopes over which it fades in.
		float edge{ 0.2f };
	};

	struct MaterialDescription
	{
		TextureRef albedo;
		TextureRef normal;
		TextureRef emissive;
		// Takes the place of the even roughness.
		TextureRef roughnessMap;
		// How much of a metal each spot is, nothing for none.
		TextureRef metalMap;
		float      emissiveIntensity{ 0.0f };
		float      roughness{ 0.8f };
		// The share of light that what is not metal mirrors head on, 0.04 for most real things.
		Vec3 reflectivity{ 0.04f, 0.04f, 0.04f };
		// The alpha of the normal texture dims the reflectivity. Without metal, only the scene's lights get more than usual of it.
		bool glossInNormalAlpha{ false };
		// How much of its surroundings the surface can mirror. Coverings have a reflectivity of their own, which only this lowers.
		float      openness{ 1.0f };
		// How much of the albedo the scene's light falls on. An effect that only shines has 0.
		float      litShare{ 1.0f };
		// How brightly light from behind shows, beside light from the front. Only for thin things such as leaves.
		float      leafLight{ 0.0f };
		bool       clampU{ false };
		bool       clampV{ false };
		// Makes the material a clear volume with moving waves, which uses only the normal texture.
		std::optional<WaterMedium> water{};
		std::vector<Covering>      coverings{};
		std::optional<SettledCover> settled{};

		std::uint64_t Hash() const;
	};

	class Material
	{
	public:
		Material(Runtime& runtime, remixapi_MaterialHandle handle, MaterialDescription description);
		~Material();
		Material(const Material&) = delete;
		Material& operator=(const Material&) = delete;

		remixapi_MaterialHandle Handle() const { return handle_; }

	private:
		Runtime&                runtime_;
		remixapi_MaterialHandle handle_;
		MaterialDescription     description_;
	};
	using MaterialRef = std::shared_ptr<Material>;

	struct Surface
	{
		std::vector<std::uint32_t> indices;
		MaterialRef                material;
	};

	class Mesh
	{
	public:
		Mesh(Runtime& runtime, remixapi_MeshHandle handle, std::vector<MaterialRef> materials);
		~Mesh();
		Mesh(const Mesh&) = delete;
		Mesh& operator=(const Mesh&) = delete;

		remixapi_MeshHandle Handle() const { return handle_; }

	private:
		Runtime&                 runtime_;
		remixapi_MeshHandle      handle_;
		std::vector<MaterialRef> materials_;
	};
	using MeshRef = std::shared_ptr<Mesh>;

	// The game's grass wind at one moment: each copy leans towards the north by a wave that runs across the land.
	struct GrassLean
	{
		BladeBend bend;
		float     strength{ 0.0f };
		float     time{ 0.0f };
		float     previousTime{ 0.0f };
		// What the wave counts its way from, as east plus north in game units.
		float waveStart{ 0.0f };
	};

	struct InstanceLook
	{
		AlphaState                     alpha{};
		remixapi_InstanceCategoryFlags categories{ 0 };
		bool                           doubleSided{ false };
		bool                           vertexColors{ false };
		bool                           vertexAlpha{ false };
		// Darkens the texture, as the game does it: on the values it shows, from 0 to 1.
		Vec3 tint{ 1.0f, 1.0f, 1.0f };
		// Solid to the eye, but the sun shines through it. Only while the runtime's shadows of blended surfaces are off.
		bool passesSunlight{ false };
	};

	struct ParticleBatch
	{
		const Texture*                  texture{ nullptr };
		std::span<const ParticleVertex> vertices{};
		bool                            additive{ false };
		// Whether the scene's light falls on it.
		bool  lit{ true };
		float emission{ 0.0f };
		float softDistance{ 0.0f };
		bool  clampU{ false };
		bool  clampV{ false };
	};

	struct Camera
	{
		Vec3  position{};
		Vec3  forward{};
		Vec3  up{};
		Vec3  right{};
		float verticalFov{ 60.0f };
		float aspect{ 1.0f };
		float nearPlane{ 1.0f };
		float farPlane{ 100000.0f };
	};

	enum class CameraOf
	{
		kWorld,
		// The player's own hands and what they hold, drawn before everything else.
		kHands
	};

	enum class MeshUpdate
	{
		kCreate,
		kRefresh
	};

	// The RTX Remix runtime, driven on the game's own D3D11 device. Everything runs on the render thread.
	class Runtime
	{
	public:
		using RetainedHandle = std::uint64_t;

		// Null when the game does not run on Remix's D3D11 or the runtime lacks a needed function.
		static std::unique_ptr<Runtime> Attach(ID3D11Device* device);

		TextureRef  ImportTexture(ID3D11Texture2D* source, std::uint64_t hash, TextureUse use, std::uint32_t maxSize);
		// Shows another picture wherever the texture is used.
		void        ReplacePicture(Texture& texture, ID3D11Texture2D* source, TextureUse use, std::uint32_t maxSize);
		MaterialRef CreateMaterial(MaterialDescription description);
		MeshRef     CreateMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces);
		// Moves the vertices of a live mesh, which keeps its place in the renderer's history.
		bool RefreshMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces);

		// With copies, the mesh is drawn once for each of them, placed relative to the transform.
		RetainedHandle CreateRetained(const Mesh& mesh, const Affine& transform, const InstanceLook& look, std::span<const Affine> copies = {});
		// The rest is what the copies were created with.
		void           LeanRetained(RetainedHandle handle, const GrassLean& lean, const Mesh& mesh, const Affine& transform, const InstanceLook& look,
			std::span<const Affine> copies);
		// The look and the transform are what the instance was last given.
		void           FlutterRetained(RetainedHandle handle, const LeafFlutter& flutter, const Mesh& mesh, const Affine& transform, const InstanceLook& look);
		void           RestyleRetained(RetainedHandle handle, const Mesh& mesh, const Affine& transform, const InstanceLook& look,
			std::span<const Affine> copies = {});
		void           DestroyRetained(RetainedHandle handle);
		void           MoveRetained(RetainedHandle handle, const Affine& transform);
		void           ShowRetained(RetainedHandle handle, bool visible);

		// Positions of everything else in the frame are relative to this origin.
		void DrawRetained(Vec3 tracedOrigin);
		void SetCamera(const Camera& camera, CameraOf what = CameraOf::kWorld);
		// Draws a mesh for this frame only.
		void Draw(const Mesh& mesh, const Affine& transform, const InstanceLook& look);
		void DrawSkinned(const Mesh& mesh, std::span<const Affine> bones, const Affine& transform, const InstanceLook& look);

		// Drawn over the traced picture, relative to the origin and in the game's axes.
		void DrawParticles(const ParticleBatch& batch);

		remixapi_LightHandle CreateLight(std::uint64_t hash, Vec3 position, const SphereEmitter& emitter);
		void                 UpdateLight(remixapi_LightHandle light, std::uint64_t hash, Vec3 position, const SphereEmitter& emitter);
		void                 DrawLight(remixapi_LightHandle light);
		void                 DestroyLight(remixapi_LightHandle light);

		void SetOption(const char* key, const char* value);
		void SetOption(const char* key, float value);
		void SetGameValue(const char* key, const char* value);

		// Ends the frame into the target; without tracing, the game's own picture stays.
		bool Render(ID3D11Texture2D* target, bool trace);

	private:
		friend class Texture;
		friend class Material;
		friend class Mesh;

		struct Exports
		{
			PFN_remixapi_RegisterD3D11Device      registerDevice;
			PFN_remixapi_RenderD3D11              render;
			PFN_remixapi_PrepareD3D11TextureEx    prepareTexture;
			PFN_remixapi_ImportD3D11TextureEx     importTexture;
			PFN_remixapi_ReplaceD3D11TextureEx    replaceTexture;
			PFN_remixapi_ReleaseD3D11Texture      releaseTexture;
			PFN_remixapi_CreateRetainedInstance   createRetained;
			PFN_remixapi_UpdateRetainedInstance   describeRetained;
			PFN_remixapi_UpdateRetainedInstances  updateRetained;
			PFN_remixapi_DestroyRetainedInstances destroyRetained;
			PFN_remixapi_DrawRetainedInstances    drawRetained;

			bool Resolve(HMODULE module);
		};

		Runtime(remixapi_Interface api, Exports exports, ID3D11Device* device);

		remixapi_ErrorCode SubmitMesh(std::uint64_t hash, const DecodedMesh& mesh, std::span<const Surface> surfaces,
			MeshUpdate update, remixapi_MeshHandle& handle);
		void FlushRetainedUpdates();

		struct PreparedPicture
		{
			remixapi_D3D11TextureToken              token{ nullptr };
			std::uint32_t                           encoding{ 0 };
			Microsoft::WRL::ComPtr<ID3D11Texture2D> image;
		};

		// Without a token when the runtime cannot use the picture.
		PreparedPicture                         Prepare(ID3D11Texture2D* source, TextureUse use, std::uint32_t maxSize);
		Microsoft::WRL::ComPtr<ID3D11Texture2D> CopyForImport(ID3D11Texture2D* source, const D3D11_TEXTURE2D_DESC& description);

		remixapi_Interface                           api_;
		Exports                                      exports_;
		Microsoft::WRL::ComPtr<ID3D11Device>         device_;
		std::vector<remixapi_RetainedInstanceUpdate> retainedUpdates_;
		bool                                         particlesRefused_{ false };
	};
}
