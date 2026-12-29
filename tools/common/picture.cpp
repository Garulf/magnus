#include "picture.h"

#include <Windows.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

namespace magnus::tools
{
	namespace
	{
		using Microsoft::WRL::ComPtr;

		struct Rgb
		{
			unsigned r, g, b;
		};

		bool Readable(DXGI_FORMAT format)
		{
			return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
			       format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_R10G10B10A2_UNORM;
		}

		Rgb Decode(DXGI_FORMAT format, const unsigned char* pixel)
		{
			if (format == DXGI_FORMAT_B8G8R8A8_UNORM)
				return { pixel[2], pixel[1], pixel[0] };
			if (format != DXGI_FORMAT_R10G10B10A2_UNORM)
				return { pixel[0], pixel[1], pixel[2] };
			std::uint32_t packed;
			std::memcpy(&packed, pixel, sizeof(packed));
			return { (packed >> 2) & 0xFF, (packed >> 12) & 0xFF, (packed >> 22) & 0xFF };
		}

		void WriteBmp(const std::string& path, UINT width, UINT height, const std::vector<char>& pixels)
		{
			const BITMAPINFOHEADER info{ sizeof(info), static_cast<LONG>(width), -static_cast<LONG>(height), 1, 32, BI_RGB };
			const BITMAPFILEHEADER header{ 0x4D42, static_cast<DWORD>(sizeof(header) + sizeof(info) + pixels.size()), 0, 0, sizeof(header) + sizeof(info) };
			std::ofstream          file(path, std::ios::binary);
			file.write(reinterpret_cast<const char*>(&header), sizeof(header));
			file.write(reinterpret_cast<const char*>(&info), sizeof(info));
			file.write(pixels.data(), static_cast<std::streamsize>(pixels.size()));
		}
	}

	float SavePicture(ID3D11Texture2D* source, const std::string& path)
	{
		D3D11_TEXTURE2D_DESC description;
		source->GetDesc(&description);
		if (!Readable(description.Format) || description.SampleDesc.Count != 1)
			return -1.0f;
		description.Usage = D3D11_USAGE_STAGING;
		description.BindFlags = 0;
		description.MiscFlags = 0;
		description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

		ComPtr<ID3D11Device>        device;
		ComPtr<ID3D11DeviceContext> context;
		ComPtr<ID3D11Texture2D>     copy;
		source->GetDevice(&device);
		device->GetImmediateContext(&context);
		if (FAILED(device->CreateTexture2D(&description, nullptr, &copy)))
			return -1.0f;
		context->CopyResource(copy.Get(), source);
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			return -1.0f;

		std::vector<char> pixels(std::size_t{ description.Width } * description.Height * 4);
		double            sum = 0.0;
		for (UINT y = 0; y < description.Height; ++y) {
			const auto* row = static_cast<const unsigned char*>(mapped.pData) + std::size_t{ y } * mapped.RowPitch;
			for (UINT x = 0; x < description.Width; ++x) {
				const auto [r, g, b] = Decode(description.Format, row + x * 4);
				auto* bgra = pixels.data() + (std::size_t{ y } * description.Width + x) * 4;
				bgra[0] = static_cast<char>(b);
				bgra[1] = static_cast<char>(g);
				bgra[2] = static_cast<char>(r);
				sum += (r + g + b) / 3.0;
			}
		}
		context->Unmap(copy.Get(), 0);
		if (!path.empty())
			WriteBmp(path, description.Width, description.Height, pixels);
		return static_cast<float>(sum / (static_cast<double>(description.Width) * description.Height));
	}
}
