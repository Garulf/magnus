#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace magnus::tools
{
	// Writes the picture of every frame it is shown as raw video with a constant frame rate, for ffmpeg to encode later.
	// Frames are read back two frames late, so that the game never waits for the graphics card.
	class Recorder
	{
	public:
		static constexpr int kFramesPerSecond = 30;

		// The file is <path>.<width>x<height>.raw, in ffmpeg's rgb24.
		Recorder(ID3D11Texture2D* example, const std::string& path);
		~Recorder();
		Recorder(const Recorder&) = delete;
		Recorder& operator=(const Recorder&) = delete;

		bool        Ready() const { return ready_; }
		std::size_t Dropped() const { return dropped_; }
		void        Add(ID3D11Texture2D* picture);

	private:
		using Clock = std::chrono::steady_clock;

		struct Slot
		{
			Microsoft::WRL::ComPtr<ID3D11Texture2D> copy;
			std::size_t                             repeats{ 0 };
		};
		struct Frame
		{
			std::vector<char> pixels;
			std::size_t       repeats;
		};

		void ReadBack(Slot& slot);
		void Write();

		Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
		std::array<Slot, 3>                         slots_;
		std::size_t                                 next_{ 0 };
		UINT                                        width_{ 0 };
		UINT                                        height_{ 0 };
		DXGI_FORMAT                                 format_{ DXGI_FORMAT_UNKNOWN };
		Clock::time_point                           start_{ Clock::now() };
		std::size_t                                 shown_{ 0 };
		std::size_t                                 dropped_{ 0 };
		bool                                        ready_{ false };

		std::ofstream           file_;
		std::mutex              mutex_;
		std::condition_variable wake_;
		std::deque<Frame>       queue_;
		bool                    done_{ false };
		std::thread             writer_;
	};
}
