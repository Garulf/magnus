#include "scene/index_readback.h"

#include "log.h"

namespace magnus
{
	namespace
	{
		std::vector<std::uint16_t> Download(ID3D11Buffer& source)
		{
			D3D11_BUFFER_DESC description;
			source.GetDesc(&description);
			description.Usage = D3D11_USAGE_STAGING;
			description.BindFlags = 0;
			description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			description.MiscFlags = 0;

			Microsoft::WRL::ComPtr<ID3D11Device>        device;
			Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
			Microsoft::WRL::ComPtr<ID3D11Buffer>        staging;
			source.GetDevice(&device);
			device->GetImmediateContext(&context);
			if (FAILED(device->CreateBuffer(&description, nullptr, &staging)))
				return {};
			context->CopyResource(staging.Get(), &source);

			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return {};
			const auto*                first = static_cast<const std::uint16_t*>(mapped.pData);
			std::vector<std::uint16_t> indices(first, first + description.ByteWidth / sizeof(std::uint16_t));
			context->Unmap(staging.Get(), 0);
			return indices;
		}
	}

	std::span<const std::uint16_t> IndexReadback::Read(ID3D11Buffer* buffer, std::size_t count)
	{
		if (!buffer)
			return {};
		auto [entry, isNew] = copies_.try_emplace(buffer);
		auto& copy = entry->second;
		if (isNew) {
			copy.source = buffer;
			copy.indices = Download(*buffer);
			log::debug("read back an index buffer of {} indices", copy.indices.size());
		}
		return copy.indices.size() >= count ? std::span<const std::uint16_t>(copy.indices).first(count) : std::span<const std::uint16_t>{};
	}
}
