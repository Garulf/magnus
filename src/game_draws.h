#pragma once

#include <d3d11.h>

namespace magnus::game_draws
{
	// Lets the game's own drawing of the world be left out while a traced picture covers it. The game still does all its
	// work up to the graphics card, so nothing else notices.
	bool Install(ID3D11DeviceContext& context, IDXGISwapChain& swapChain);

	// From here to the next picture everything is drawn.
	void DrawAll();
	// Leaves the world out from the next picture on.
	void SkipWorldAfterThisPicture();
}
