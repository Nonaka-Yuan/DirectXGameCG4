#include "TextureCapture.h"

#include <cstring>
#include <filesystem>
#include <format>

#include "externals/DirectXTex/DirectXTex.h"

#include "Base/GraphicsDevice.h"
#include "Base/GpuCheck.h"
#include "Graphics/RenderFormats.h"

namespace EwanEngine {

	//=============================================================================
	// 絵を PNG に書き出す
	//=============================================================================


	// ===== 描き終えた絵を PNG に書く =====
	bool SaveTextureToPng(GpuResource& texture, const std::wstring& path, std::string& error) {
		if (!texture) { error = "no image"; return false; }
		const D3D12_RESOURCE_DESC desc = texture.Get()->GetDesc();
		// 下で 1画素 4 バイトとして写すので、HDR の絵などは断る
		if (desc.Format != kDisplayFormat) { error = "the image is not in the display format"; return false; }

		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		ID3D12Device* device = dx->GetDevice().Get();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();

		// --- 読み戻し用のバッファを作る ---
		// テクスチャは行の幅が 256 バイト境界にそろうので、その並びで読み戻し用のバッファへ写す
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
		UINT rows = 0;
		UINT64 rowBytes = 0;
		UINT64 totalBytes = 0;
		device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &rowBytes, &totalBytes);

		D3D12_HEAP_PROPERTIES heap{};
		heap.Type = D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC bufferDesc{};
		bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		bufferDesc.Width = totalBytes;
		bufferDesc.Height = 1;
		bufferDesc.DepthOrArraySize = 1;
		bufferDesc.MipLevels = 1;
		bufferDesc.SampleDesc.Count = 1;
		bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		EW_CHECK_HR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)));

		// --- GPU でバッファへ写す（終わったら元の状態に戻す） ---
		const D3D12_RESOURCE_STATES before = texture.state;
		TransitionNow(commandList, texture, D3D12_RESOURCE_STATE_COPY_SOURCE);
		D3D12_TEXTURE_COPY_LOCATION dst{};
		dst.pResource = readback.Get();
		dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		dst.PlacedFootprint = footprint;
		D3D12_TEXTURE_COPY_LOCATION src{};
		src.pResource = texture.Get();
		src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		src.SubresourceIndex = 0;
		commandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
		TransitionNow(commandList, texture, before);

		// ここまでを GPU に流して終わるのを待つ（この後のフレームの記録は、新しく開き直したリストへ続く）
		dx->WaitForGPU();

		// --- 画像にして PNG に書く ---
		uint8_t* mapped = nullptr;
		const D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(totalBytes) };
		EW_CHECK_HR(readback->Map(0, &readRange, reinterpret_cast<void**>(&mapped)));
		DirectX::ScratchImage image;
		HRESULT hr = image.Initialize2D(kDisplayFormat, footprint.Footprint.Width, footprint.Footprint.Height, 1, 1);
		if (SUCCEEDED(hr)) {
			const DirectX::Image* out = image.GetImage(0, 0, 0);
			for (UINT y = 0; y < footprint.Footprint.Height; ++y) {
				uint8_t* row = out->pixels + y * out->rowPitch;
				std::memcpy(row, mapped + footprint.Offset + y * footprint.Footprint.RowPitch, footprint.Footprint.Width * 4);
				// 描画先の a は合成の都合の値なので、画像としては不透明にする
				for (UINT x = 0; x < footprint.Footprint.Width; ++x) { row[x * 4 + 3] = 255; }
			}
			std::filesystem::create_directories(std::filesystem::path(path).parent_path());
			hr = DirectX::SaveToWICFile(*out, DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), path.c_str());
		}
		const D3D12_RANGE noWrite{ 0, 0 };
		readback->Unmap(0, &noWrite);
		if (FAILED(hr)) {
			error = std::format("cannot write PNG (HRESULT 0x{:08X})", static_cast<unsigned>(hr));
			return false;
		}
		return true;
	}
}
