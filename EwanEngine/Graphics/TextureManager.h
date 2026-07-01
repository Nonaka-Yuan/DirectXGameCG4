#pragma once
#include <string>
#include <unordered_map>
#include <vector>
#include <wrl.h>
#include <d3d12.h>
#include "externals/DirectXTex/DirectXTex.h"
#include "EwanEngine\Base\DirectXCommon.h"

namespace EwanEngine {
	class TextureManager {
	public:
		// シングルトンインスタンスの取得
		static TextureManager* GetInstance();

		// 初期化
		void Initialize(DirectXCommon* dxCommon);

		void Finalize();

		// テクスチャの読み込み (ファイルパスを指定して、テクスチャハンドルを返す)
		uint32_t Load(const std::string& filePath);

		// 描画時に使用するSRVのGPUハンドルを取得
		D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(uint32_t textureHandle);

	private:
		TextureManager() = default;
		~TextureManager() = default;
		TextureManager(const TextureManager&) = delete;
		TextureManager& operator=(const TextureManager&) = delete;

		// 内部で使用するヘルパー関数 (main.cpp から移動)
		DirectX::ScratchImage LoadTextureFile(const std::string& filePath);
		Microsoft::WRL::ComPtr<ID3D12Resource> CreateTextureResource(const DirectX::TexMetadata& metadata);
		Microsoft::WRL::ComPtr<ID3D12Resource> UploadTextureData(
			Microsoft::WRL::ComPtr<ID3D12Resource> texture,
			const DirectX::ScratchImage& mipImages);

	private:
		DirectXCommon* dxCommon_ = nullptr;

		// 1つのテクスチャに関するデータをまとめた構造体
		struct TextureData {
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource; // 転送用バッファ（実行完了まで保持）
			uint32_t srvIndex;
			D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle;
			D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle;
		};

		// <ファイルパス, テクスチャハンドル> のマップ (二重読み込み防止用)
		std::unordered_map<std::string, uint32_t> textureHandleMap_;

		// 実際のテクスチャデータを格納する配列
		std::vector<TextureData> textures_;
	};
}