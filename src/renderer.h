#pragma once

#include "core/geometry.h"
#include "core/settings.h"
#include "remix/runtime.h"
#include "scene/grade.h"
#include "scene/lights.h"
#include "scene/shapes.h"
#include "scene/sky.h"

#include <cstdint>
#include <memory>

namespace magnus
{
	// Replaces the game's finished picture with a path traced one, just before the interface is drawn over it.
	class Renderer
	{
	public:
		explicit Renderer(const Settings& settings);

		void OnInterfaceDraw();

	private:
		struct Session
		{
			Session(std::unique_ptr<Runtime> attached, const Settings& settings);

			std::unique_ptr<Runtime> runtime;
			ShapeTracker             shapes;
			LightTracker             lights;
			SkyBridge                sky;
			GradeBridge              grade;
			RenderOrigin             origin;
			std::uint64_t            framesInPlace{ 0 };
		};

		bool Start();
		void SubmitScene(RE::NiCamera& camera);
		void LogFirstFrame(const Camera& camera, Vec3 position);

		const Settings&          settings_;
		std::unique_ptr<Session> session_;
		bool                     attempted_{ false };
		bool                     skipsWorld_{ false };
		bool                     loggedFirstFrame_{ false };
		bool                     loggedFailure_{ false };
	};
}
