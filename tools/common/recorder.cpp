#include "recorder.h"

#include "picture.h"

#include <cstring>
#include <format>
#include <utility>

namespace magnus::tools
{
	namespace
	{
		constexpr std::size_t kLongestQueue = 90;

		// Without the alpha channel, to spare the disk.
		std::vector<char> Pack(DXGI_FORMAT format, const std::vector<char>& pixels)
		{
			std::vector<char> packed;
			packed.reserve(pixels.size() / 4 * 3);
			for (std::size_t i = 0; i < pixels.size(); i += 4) {
				const auto [r, g, b] = Decode(format, reinterpret_cast<const unsigned char*>(pixels.data() + i));
				packed.insert(packed.end(), { static_cast<char>(r), static_cast<char>(g), static_cast<char>(b) });
			}
			return packed;
		}
	}

	Recorder::Recorder(ID3D11Texture2D* example, const std::string& path)
	{
		D3D11_TEXTURE2D_DESC description;
		example->GetDesc(&description);
		format_ = description.Format;
		if (!Readable(format_) || description.SampleDesc.Count != 1)
			return;
		width_ = description.Width;
		height_ = description.Height;
		description.Usage = D3D11_USAGE_STAGING;
		description.BindFlags = 0;
		description.MiscFlags = 0;
		description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

		Microsoft::WRL::ComPtr<ID3D11Device> device;
		example->GetDevice(&device);
		device->GetImmediateContext(&context_);
		for (auto& slot : slots_) {
			if (FAILED(device->CreateTexture2D(&description, nullptr, &slot.copy)))
				return;
		}
		file_.open(std::format("{}.{}x{}.raw", path, width_, height_), std::ios::binary);
		ready_ = file_.is_open();
		if (ready_)
			writer_ = std::thread([this] { Write(); });
	}

	Recorder::~Recorder()
	{
		if (!ready_)
			return;
		for (std::size_t i = 0; i < slots_.size(); ++i)
			ReadBack(slots_[(next_ + i) % slots_.size()]);
		{
			const std::scoped_lock lock(mutex_);
			done_ = true;
		}
		wake_.notify_one();
		writer_.join();
	}

	void Recorder::Add(ID3D11Texture2D* picture)
	{
		const auto due = static_cast<std::size_t>(std::chrono::duration<double>(Clock::now() - start_).count() * kFramesPerSecond) + 1;
		if (!ready_ || due <= shown_)
			return;
		auto& slot = slots_[next_];
		ReadBack(slot);
		context_->CopyResource(slot.copy.Get(), picture);
		slot.repeats = due - std::exchange(shown_, due);
		next_ = (next_ + 1) % slots_.size();
	}

	void Recorder::ReadBack(Slot& slot)
	{
		const auto               repeats = std::exchange(slot.repeats, 0);
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (repeats == 0 || FAILED(context_->Map(slot.copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			return;
		const std::size_t rowSize = std::size_t{ width_ } * 4;
		Frame             frame{ std::vector<char>(rowSize * height_), repeats };
		for (UINT y = 0; y < height_; ++y)
			std::memcpy(frame.pixels.data() + y * rowSize, static_cast<const char*>(mapped.pData) + std::size_t{ y } * mapped.RowPitch, rowSize);
		context_->Unmap(slot.copy.Get(), 0);
		{
			const std::scoped_lock lock(mutex_);
			if (queue_.size() >= kLongestQueue) {
				// The newest one stands in for it, so that the video keeps its length.
				++dropped_;
				queue_.back().repeats += repeats;
				return;
			}
			queue_.push_back(std::move(frame));
		}
		wake_.notify_one();
	}

	void Recorder::Write()
	{
		std::unique_lock lock(mutex_);
		while (true) {
			wake_.wait(lock, [this] { return done_ || !queue_.empty(); });
			if (queue_.empty())
				return;
			const Frame frame = std::move(queue_.front());
			queue_.pop_front();
			lock.unlock();
			const auto packed = Pack(format_, frame.pixels);
			for (std::size_t i = 0; i < frame.repeats; ++i)
				file_.write(packed.data(), static_cast<std::streamsize>(packed.size()));
			lock.lock();
		}
	}
}
