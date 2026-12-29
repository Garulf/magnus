#include "game_draws.h"

#include "log.h"

#include "game_headers.h"

#include <RE/B/BSShaderRenderTargets.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <tuple>
#include <utility>

#include <wrl/client.h>

namespace magnus::game_draws
{
	namespace
	{
		bool          skipping = false;
		bool          skipAfterPicture = false;
		std::uint64_t skipped = 0;
		std::uint64_t kept = 0;
		std::uint64_t pictures = 0;

		// The game uses what it draws here later, as a texture or a file.
		constexpr std::array kLasting{
			RE::RENDER_TARGETS::kPLAYER_FACEGEN_TINT,
			RE::RENDER_TARGETS::kLOCAL_MAP,
			RE::RENDER_TARGETS::kLOCAL_MAP_SWAP,
			RE::RENDER_TARGETS::kSAVE_GAME_SCREENSHOT,
			RE::RENDER_TARGETS::kSCREENSHOT,
			RE::RENDER_TARGETS::kBOOK_TEXT_0,
			RE::RENDER_TARGETS::kBOOK_TEXT_1,
			RE::RENDER_TARGETS::kBOOK_TEXT_2,
			RE::RENDER_TARGETS::kBOOK_TEXT_3,
		};

		bool DrawsSomethingLasting(ID3D11DeviceContext& context)
		{
			Microsoft::WRL::ComPtr<ID3D11RenderTargetView> bound;
			context.OMGetRenderTargets(1, &bound, nullptr);
			if (!bound)
				return false;
			const auto& targets = RE::BSGraphics::Renderer::GetSingleton()->GetRuntimeData().renderTargets;
			return std::ranges::any_of(kLasting, [&](auto target) { return reinterpret_cast<ID3D11RenderTargetView*>(targets[target].RTV) == bound.Get(); });
		}

		bool Skips(ID3D11DeviceContext& context)
		{
			if (!skipping)
				return false;
			const bool lasting = DrawsSomethingLasting(context);
			++(lasting ? kept : skipped);
			return !lasting;
		}

		// Replaces one entry of an object's table of functions.
		template <class Function>
		bool Replace(void* object, std::size_t slot, Function* replacement, Function*& original)
		{
			auto** entry = *static_cast<void***>(object) + slot;
			DWORD  protection = 0;
			if (!VirtualProtect(entry, sizeof(*entry), PAGE_READWRITE, &protection))
				return false;
			original = reinterpret_cast<Function*>(std::exchange(*entry, reinterpret_cast<void*>(replacement)));
			VirtualProtect(entry, sizeof(*entry), protection, &protection);
			return true;
		}

		// A call that puts something on the graphics card, named by its place in the context's table.
		template <std::size_t Slot, class... Arguments>
		struct Call
		{
			using Function = void STDMETHODCALLTYPE(ID3D11DeviceContext*, Arguments...);
			static inline Function* original = nullptr;

			static void STDMETHODCALLTYPE Run(ID3D11DeviceContext* context, Arguments... arguments)
			{
				if (!Skips(*context))
					original(context, arguments...);
			}

			static bool Install(ID3D11DeviceContext& context) { return Replace(&context, Slot, &Run, original); }
		};

		using Calls = std::tuple<
			Call<12, UINT, UINT, INT>,              // DrawIndexed
			Call<13, UINT, UINT>,                   // Draw
			Call<20, UINT, UINT, UINT, INT, UINT>,  // DrawIndexedInstanced
			Call<21, UINT, UINT, UINT, UINT>,       // DrawInstanced
			Call<38>,                               // DrawAuto
			Call<39, ID3D11Buffer*, UINT>,          // DrawIndexedInstancedIndirect
			Call<40, ID3D11Buffer*, UINT>,          // DrawInstancedIndirect
			Call<41, UINT, UINT, UINT>,             // Dispatch
			Call<42, ID3D11Buffer*, UINT>>;         // DispatchIndirect

		constexpr std::size_t kPresentSlot = 8;
		using Present = HRESULT STDMETHODCALLTYPE(IDXGISwapChain*, UINT, UINT);
		Present* originalPresent = nullptr;

		HRESULT STDMETHODCALLTYPE OnPresent(IDXGISwapChain* swapChain, UINT interval, UINT flags)
		{
			constexpr std::uint64_t kLogEvery = 300;
			skipping = false;
			const auto result = originalPresent(swapChain, interval, flags);
			skipping = std::exchange(skipAfterPicture, false);
			if (++pictures % kLogEvery == 0)
				log::debug("the game's own drawing: {} calls skipped, {} kept in {} pictures", std::exchange(skipped, 0), std::exchange(kept, 0), kLogEvery);
			return result;
		}
	}

	bool Install(ID3D11DeviceContext& context, IDXGISwapChain& swapChain)
	{
		return std::apply([&](auto... call) { return (decltype(call)::Install(context) && ...); }, Calls{}) &&
		       Replace(&swapChain, kPresentSlot, &OnPresent, originalPresent);
	}

	void DrawAll()
	{
		skipping = false;
	}

	void SkipWorldAfterThisPicture()
	{
		skipAfterPicture = true;
	}
}
