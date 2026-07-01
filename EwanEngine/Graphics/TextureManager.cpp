#include "TextureManager.h"
#include "externals/DirectXTex/d3dx12.h"
#include <cassert>

#pragma comment(lib, "DirectXTex.lib")

namespace EwanEngine {
	// 文字列変換
	static std::wstring ConvertString(const std::string& str) {
		if (str.empty()) return std::wstring();
		auto sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(&str[0]), static_cast<int>(str.size()), NULL, 0);
		if (sizeNeeded == 0) return std::wstring();
		std::wstring result(sizeNeeded, 0);
		MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(&str[0]), static_cast<int>(str.size()), &result[0], sizeNeeded);
		return result;
	}

	TextureManager* TextureManager::GetInstance() {
		static TextureManager instance;
		return &instance;
	}

	void TextureManager::Initialize(DirectXCommon* dxCommon) {
		assert(dxCommon);
		dxCommon_ = dxCommon;
	}

	void TextureManager::Finalize() {
		textureHandleMap_.clear();
		textures_.clear();

		// ポインタも初期化
		dxCommon_ = nullptr;
	}

	uint32_t TextureManager::Load(const std::string& filePath) {
		// 1. すでに読み込まれているかチェック
		auto it = textureHandleMap_.find(filePath);
		if (it != textureHandleMap_.end()) {
			return it->second; // 読み込み済みならそのハンドルを返す
		}

		// 2. 新しいテクスチャの読み込み・リソース作成・転送
		DirectX::ScratchImage mipImages = LoadTextureFile(filePath);
		const DirectX::TexMetadata& metadata = mipImages.GetMetadata();

		TextureData textureData;
		textureData.resource = CreateTextureResource(metadata);
		textureData.intermediateResource = UploadTextureData(textureData.resource, mipImages);

		// 3. SRVの作成
		textureData.srvIndex = dxCommon_->AllocateSrvIndex();

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = metadata.format;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MipLevels = UINT(metadata.mipLevels);

		// DirectXCommonからハンドルの取得
		textureData.cpuHandle = dxCommon_->GetSrvCPUHandle(textureData.srvIndex);
		textureData.gpuHandle = dxCommon_->GetSrvGPUHandle(textureData.srvIndex);

		dxCommon_->GetDevice()->CreateShaderResourceView(textureData.resource.Get(), &srvDesc, dxCommon_->GetSrvCPUHandle(textureData.srvIndex));

		// 4. 管理用コンテナに登録
		uint32_t handle = static_cast<uint32_t>(textures_.size());
		textures_.push_back(textureData);
		textureHandleMap_[filePath] = handle;

		return handle;
	}

	D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(uint32_t textureHandle) {
		assert(textureHandle < textures_.size());
		return textures_[textureHandle].gpuHandle;
	}

	DirectX::ScratchImage TextureManager::LoadTextureFile(const std::string& filePath) {
		if (filePath.empty()) {
			OutputDebugStringA("WARNING: textureFilePath is empty.\n");
			return DirectX::ScratchImage();
		}
		DirectX::ScratchImage image{};
		std::wstring filePathW = ConvertString(filePath);
		HRESULT hr = DirectX::LoadFromWICFile(filePathW.c_str(), DirectX::WIC_FLAGS_NONE, nullptr, image);
		assert(SUCCEEDED(hr));

		DirectX::ScratchImage mipImages{};
		if (image.GetMetadata().width == 1 && image.GetMetadata().height == 1) {
			mipImages = std::move(image); // 元の画像をそのまま使う
		} else {
			// 通常のサイズ（2x2以上）なら今まで通りミップマップを生成する
			hr = DirectX::GenerateMipMaps(image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::TEX_FILTER_DEFAULT, 0, mipImages);
			assert(SUCCEEDED(hr));
		}

		return mipImages;
	}

	Microsoft::WRL::ComPtr<ID3D12Resource> TextureManager::CreateTextureResource(const DirectX::TexMetadata& metadata) {
		D3D12_RESOURCE_DESC resourceDesc{};
		resourceDesc.Width = UINT(metadata.width);
		resourceDesc.Height = UINT(metadata.height);
		resourceDesc.MipLevels = UINT16(metadata.mipLevels);
		resourceDesc.DepthOrArraySize = UINT16(metadata.arraySize);
		resourceDesc.Format = metadata.format;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION(metadata.dimension);

		D3D12_HEAP_PROPERTIES heapProperties{};
		heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
		heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
		heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;

		Microsoft::WRL::ComPtr<ID3D12Resource> resource = nullptr;
		HRESULT hr = dxCommon_->GetDevice()->CreateCommittedResource(
			&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&resource));
		assert(SUCCEEDED(hr));
		return resource;
	}

	Microsoft::WRL::ComPtr<ID3D12Resource> TextureManager::UploadTextureData(
		Microsoft::WRL::ComPtr<ID3D12Resource> texture,
		const DirectX::ScratchImage& mipImages) {
		auto device = dxCommon_->GetDevice();
		auto commandList = dxCommon_->GetCommandList();

		std::vector<D3D12_SUBRESOURCE_DATA> subResources;
		DirectX::PrepareUpload(device.Get(), mipImages.GetImages(), mipImages.GetImageCount(), mipImages.GetMetadata(), subResources);
		uint64_t intermediateSize = GetRequiredIntermediateSize(texture.Get(), 0, UINT(subResources.size()));

		Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource = dxCommon_->CreateBufferResource(intermediateSize);
		UpdateSubresources(commandList, texture.Get(), intermediateResource.Get(), 0, 0, UINT(subResources.size()), subResources.data());

		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
		barrier.Transition.pResource = texture.Get();
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_GENERIC_READ;
		commandList->ResourceBarrier(1, &barrier);

		return intermediateResource;
	}
}