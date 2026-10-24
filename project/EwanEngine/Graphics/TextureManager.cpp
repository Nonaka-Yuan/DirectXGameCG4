#include "TextureManager.h"
#include "Base/AssetPath.h"
#include "externals/DirectXTex/d3dx12.h"
#include <cassert>
#include <cstring>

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
		freeSlots_.clear();

		// ポインタも初期化
		dxCommon_ = nullptr;
	}

	void TextureManager::UnloadGameTextures() {
		for (auto it = textureHandleMap_.begin(); it != textureHandleMap_.end();) {
			TextureData& data = textures_[it->second];
			if (data.persistent) {
				++it;
				continue;
			}

			// SRV枠はGPUが読み終わるまで1フレーム寝かせてから返る（FreeSrvIndex 側の決まり）
			dxCommon_->FreeSrvIndex(data.srvIndex);
			data = TextureData{};
			freeSlots_.push_back(it->second);
			it = textureHandleMap_.erase(it);
		}
	}

	size_t TextureManager::GetLoadedCount(bool persistent) const {
		size_t count = 0;
		for (const auto& [key, handle] : textureHandleMap_) {
			if (textures_[handle].persistent == persistent) {
				++count;
			}
		}
		return count;
	}

	uint32_t TextureManager::Load(const std::string& filePath) {
		std::string actualPath = filePath.empty() ? EngineAsset("resources/white1x1.png") : filePath;


		auto it = textureHandleMap_.find(actualPath);
		if (it != textureHandleMap_.end()) {
			return it->second; // 読み込み済みならそのハンドルを返す
		}

		// 2. 新しいテクスチャの読み込み・リソース作成・転送
		DirectX::ScratchImage mipImages = LoadTextureFile(actualPath);
		return RegisterTexture(actualPath, mipImages);
	}

	uint32_t TextureManager::LoadFromMemory(const std::string& key, const void* data, size_t byteSize) {
		// 1. 読み込み済みならそのハンドルを返す
		auto it = textureHandleMap_.find(key);
		if (it != textureHandleMap_.end()) {
			return it->second;
		}

		// 2. 新しいテクスチャの読み込み・リソース作成・転送
		DirectX::ScratchImage mipImages = LoadTextureMemory(data, byteSize);
		return RegisterTexture(key, mipImages);
	}

	uint32_t TextureManager::CreateFromPixels(const std::string& key, const void* rgba, uint32_t width, uint32_t height) {
		auto it = textureHandleMap_.find(key);
		if (it != textureHandleMap_.end()) {
			return it->second;
		}
		return RegisterTexture(key, MakeImageFromPixels(rgba, width, height));
	}

	void TextureManager::UpdatePixels(uint32_t textureHandle, const void* rgba) {
		assert(textureHandle < textures_.size());
		TextureData& data = textures_[textureHandle];
		DirectX::ScratchImage image = MakeImageFromPixels(rgba, data.width, data.height);

		// 読む状態から書き込み先へ戻して転送する（転送の最後で読む状態へ戻る）
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = data.resource.Get();
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_GENERIC_READ;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
		dxCommon_->GetCommandList()->ResourceBarrier(1, &barrier);

		// 前の転送の中間バッファは、GPU が読み終わってから手放す（同じフレームで2回書き換えても壊れないように）
		dxCommon_->ReleaseAfterGpu(data.intermediateResource);
		data.intermediateResource = UploadTextureData(data.resource, image);
	}

	DirectX::ScratchImage TextureManager::MakeImageFromPixels(const void* rgba, uint32_t width, uint32_t height) {
		DirectX::ScratchImage image{};
		HRESULT hr = image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, width, height, 1, 1);
		assert(SUCCEEDED(hr));
		(void)hr;
		const DirectX::Image* dst = image.GetImage(0, 0, 0);
		const uint8_t* src = static_cast<const uint8_t*>(rgba);
		const size_t rowBytes = static_cast<size_t>(width) * 4;
		for (uint32_t y = 0; y < height; ++y) {
			std::memcpy(dst->pixels + y * dst->rowPitch, src + y * rowBytes, rowBytes);
		}
		return image;
	}

	uint32_t TextureManager::RegisterTexture(const std::string& key, const DirectX::ScratchImage& mipImages) {
		const DirectX::TexMetadata& metadata = mipImages.GetMetadata();

		TextureData textureData;
		textureData.width = static_cast<uint32_t>(metadata.width);
		textureData.height = static_cast<uint32_t>(metadata.height);
		textureData.resource = CreateTextureResource(metadata);
		textureData.intermediateResource = UploadTextureData(textureData.resource, mipImages);

		// 3. SRVの作成
		textureData.srvIndex = dxCommon_->AllocateSrvIndex();

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = metadata.format;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		
		if (metadata.IsCubemap()) {
			srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
			srvDesc.TextureCube.MostDetailedMip = 0;
			srvDesc.TextureCube.MipLevels = UINT_MAX;
			srvDesc.TextureCube.ResourceMinLODClamp = 0.0f;
		} else {
			srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			srvDesc.Texture2D.MipLevels = UINT(metadata.mipLevels);
		}
		// DirectXCommonからハンドルの取得
		textureData.cpuHandle = dxCommon_->GetSrvCPUHandle(textureData.srvIndex);
		textureData.gpuHandle = dxCommon_->GetSrvGPUHandle(textureData.srvIndex);

		dxCommon_->GetDevice()->CreateShaderResourceView(textureData.resource.Get(), &srvDesc, dxCommon_->GetSrvCPUHandle(textureData.srvIndex));

		// エンジンの素材はゲームを片付けても残す。エンジン側が番号を覚えたまま使い続けるため
		textureData.persistent = IsEngineAsset(key);

		// 4. 管理用コンテナに登録。空いた枠があれば詰める（ゲームを入れ替えるたびに伸び続けないように）
		uint32_t handle = 0;
		if (!freeSlots_.empty()) {
			handle = freeSlots_.back();
			freeSlots_.pop_back();
			textures_[handle] = textureData;
		} else {
			handle = static_cast<uint32_t>(textures_.size());
			textures_.push_back(textureData);
		}
		textureHandleMap_[key] = handle;

		return handle;
	}

	D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(uint32_t textureHandle) {
		assert(textureHandle < textures_.size());
		return textures_[textureHandle].gpuHandle;
	}

	float TextureManager::GetTextureAspect(uint32_t textureHandle) const {
		// 呼ぶ側が「読めていなければ触らない」を選べるように、ここでは止めずに0を返す
		if (textureHandle >= textures_.size()) {
			return 0.0f;
		}
		const TextureData& data = textures_[textureHandle];
		if (data.height == 0) {
			return 0.0f;
		}
		return static_cast<float>(data.width) / static_cast<float>(data.height);
	}

	DirectX::ScratchImage TextureManager::LoadTextureFile(const std::string& filePath) {
		if (filePath.empty()) {
			OutputDebugStringA("WARNING: textureFilePath is empty.\n");
			return DirectX::ScratchImage();
		}
		DirectX::ScratchImage image{};
		HRESULT hr;
		std::wstring filePathW = ConvertString(filePath);
		if (filePathW.ends_with(L"dds")) {
			hr = DirectX::LoadFromDDSFile(filePathW.c_str(), DirectX::DDS_FLAGS_NONE, nullptr, image);
		} else {
			hr = DirectX::LoadFromWICFile(filePathW.c_str(), DirectX::WIC_FLAGS_FORCE_SRGB, nullptr, image);
		}
		assert(SUCCEEDED(hr));

		DirectX::ScratchImage mipImages{};

		if (DirectX::IsCompressed(image.GetMetadata().format)) {
			mipImages = std::move(image);
		} else {
			hr = DirectX::GenerateMipMaps(image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::TEX_FILTER_SRGB, 0, mipImages);
			if (FAILED(hr)) {
				// ミップマップ生成に失敗した場合（1x1画像など）は、元画像をそのまま使う
				mipImages = std::move(image);
			}
		}


		return mipImages;
	}

	DirectX::ScratchImage TextureManager::LoadTextureMemory(const void* data, size_t byteSize) {
		if (!data || byteSize == 0) {
			OutputDebugStringA("WARNING: embedded texture data is empty.\n");
			return DirectX::ScratchImage();
		}
		DirectX::ScratchImage image{};

		// 埋め込みデータは拡張子が分からないため、WIC(PNG/JPG等)で試してからDDSにフォールバックする
		HRESULT hr = DirectX::LoadFromWICMemory(data, byteSize, DirectX::WIC_FLAGS_FORCE_SRGB, nullptr, image);
		if (FAILED(hr)) {
			hr = DirectX::LoadFromDDSMemory(data, byteSize, DirectX::DDS_FLAGS_NONE, nullptr, image);
		}
		assert(SUCCEEDED(hr));

		DirectX::ScratchImage mipImages{};

		if (DirectX::IsCompressed(image.GetMetadata().format)) {
			mipImages = std::move(image);
		} else {
			hr = DirectX::GenerateMipMaps(image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::TEX_FILTER_SRGB, 0, mipImages);
			if (FAILED(hr)) {
				// ミップマップ生成に失敗した場合（1x1画像など）は、元画像をそのまま使う
				mipImages = std::move(image);
			}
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