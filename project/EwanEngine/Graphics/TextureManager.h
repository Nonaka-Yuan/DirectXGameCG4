#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include <wrl.h>
#include <d3d12.h>

#include "Base/GraphicsDevice.h"
// DirectXTex は TextureManager.cpp だけで使う。ヘッダでは名前だけ（使う側に DirectXTex を巻き込まない）
namespace DirectX {
	class ScratchImage;
	struct TexMetadata;
}

namespace EwanEngine {

	/// <summary>
	/// テクスチャの読み込み、SRV管理、およびリソース転送を統括するマネージャークラス
	/// </summary>
	/// <remarks>
	/// シングルトンパターンを適用しています。
	/// WIC形式(PNG/JPG等)に加え、DDS形式(キューブマップ等)の読み込み、およびミップマップの自動生成に対応しています。
	/// </remarks>
	class TextureManager {
	public:
		// --- 初期化・終了 ---
		/// <summary>
		/// シングルトンインスタンスを取得します。
		/// </summary>
		/// <returns>TextureManagerのユニークインスタンスへのポインタ</returns>
		static TextureManager* GetInstance();

		/// <summary>
		/// マネージャーの初期化を行います。
		/// </summary>
		/// <param name="graphicsDevice">共通のDirectXコンテキストへのポインタ</param>
		void Initialize(GraphicsDevice* graphicsDevice);

		/// <summary>
		/// 管理している全リソースを解放し、終了処理を行います。
		/// </summary>
		void Finalize();

		// --- 読み込む・作る ---
		/// <summary>
		/// テクスチャファイルを読み込み、管理用のハンドルを返します。
		/// </summary>
		/// <param name="filePath">読み込むテクスチャのファイルパス (空文字の場合はデフォルトの白テクスチャをロード)</param>
		/// <returns>テクスチャを識別する一意のハンドル(インデックス)</returns>
		/// <remarks>
		/// 既に同じパスのファイルが読み込まれている場合は、既存のハンドルを返して二重ロードを防止します。
		/// </remarks>
		uint32_t Load(const std::string& filePath);

		/// <summary>
		/// メモリ上にある画像データを読み込み、管理用のハンドルを返します。
		/// </summary>
		/// <param name="key">キャッシュ用の一意な識別名 (例: "resources/OO_run/OO_run.glb*0")</param>
		/// <param name="data">画像ファイル(PNG/JPG/DDS等)のバイト列先頭</param>
		/// <param name="byteSize">バイト列のサイズ</param>
		/// <returns>テクスチャを識別する一意のハンドル(インデックス)</returns>
		/// <remarks>
		/// glTF(.glb)に埋め込まれたテクスチャのように、ディスク上にファイルが存在しない場合に使用します。
		/// keyが既に読み込み済みの場合は、既存のハンドルを返して二重ロードを防止します。
		/// </remarks>
		uint32_t LoadFromMemory(const std::string& key, const void* data, size_t byteSize);

		/// <summary>
		/// RGBA（1ピクセル4バイト、R8G8B8A8_UNORM）のピクセル列からテクスチャを作ります。ミップマップは作りません。
		/// </summary>
		/// <param name="key">キャッシュ用の一意な識別名。読み込み済みならそのハンドルを返します（中身は書き換えません）</param>
		/// <remarks>
		/// 文字の置き場（`Font`）のように、プログラムで描いた絵に使います。後から `UpdatePixels` で中身を差し替えられます。
		/// </remarks>
		uint32_t CreateFromPixels(const std::string& key, const void* rgba, uint32_t width, uint32_t height);

		/// <summary>
		/// `CreateFromPixels` で作ったテクスチャの中身を、同じ大きさのピクセル列で丸ごと差し替えます。
		/// </summary>
		/// <remarks>
		/// 転送の命令を今のコマンドリストに積むので、**このテクスチャを使う描画より前に呼んでください。**
		/// </remarks>
		void UpdatePixels(uint32_t textureHandle, const void* rgba);

		// --- 値を見る ---
		/// <summary>
		/// コマンドリストへの設定に必要な、SRVのGPU記述子ハンドルを取得します。
		/// </summary>
		/// <param name="textureHandle">Load関数から取得したテクスチャハンドル</param>
		/// <returns>D3D12_GPU_DESCRIPTOR_HANDLE</returns>
		D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(uint32_t textureHandle);

		/// <summary>SRV のヒープの中の番号（ヒープ全体を配列として読むシェーダ用。GPU で動かす粒）</summary>
		uint32_t GetSrvIndex(uint32_t textureHandle) const { return textures_[textureHandle].srvIndex; }

		/// <summary>
		/// 読み込んだ絵の縦横比（幅 / 高さ）。読めていなければ0。
		/// </summary>
		/// <param name="textureHandle">Load関数から取得したテクスチャハンドル</param>
		/// <remarks>
		/// **絵を潰さずに置きたいときに使います。** 置く大きさは呼ぶ側が決めるものですが、
		/// **比だけは絵が持っています。** 描き直しで縦横が変わっても、
		/// 比をここから取っていれば置き直さずに済みます。
		/// </remarks>
		float GetTextureAspect(uint32_t textureHandle) const;

		/// <summary>読み込んだ絵の大きさ（ピクセル）。読めていなければ false（UI の 9 スライスで、絵の端の画素を割合に直すのに使う）</summary>
		bool GetTextureSize(uint32_t textureHandle, uint32_t& width, uint32_t& height) const;

		// --- 片付け ---
		/// <summary>
		/// ゲームが読んだテクスチャを全部手放します。エンジンの素材（`EngineAsset` のパス）は残します。
		/// </summary>
		/// <remarks>
		/// **GPUが使い終わっている状態で呼んでください**（`GraphicsDevice::WaitForGPU` の後）。
		/// 手放したハンドルを持ち続けている側がいると、次に読んだ別の絵を指すことになります。
		/// </remarks>
		void UnloadGameTextures();

		/// <summary>読み込み済みの数。persistent が true ならエンジンの素材、false ならゲームの素材</summary>
		size_t GetLoadedCount(bool persistent) const;

	private:
		// シングルトンのため外部からの生成・コピーを禁止
		TextureManager() = default;
		~TextureManager() = default;
		TextureManager(const TextureManager&) = delete;
		TextureManager& operator=(const TextureManager&) = delete;

		// --- 画像を読む・GPU へ送る ---
		/// <summary>
		/// ディスク上のテクスチャファイルを読み込み、イメージデータを生成します。
		/// </summary>
		/// <param name="filePath">ファイルパス (.dds または WIC対応形式)</param>
		/// <returns>読み込まれた、またはミップマップ生成済みのイメージデータ</returns>
		DirectX::ScratchImage LoadTextureFile(const std::string& filePath);

		/// <summary>
		/// メモリ上の画像データを読み込み、イメージデータを生成します。
		/// </summary>
		/// <param name="data">画像ファイルのバイト列先頭</param>
		/// <param name="byteSize">バイト列のサイズ</param>
		/// <returns>読み込まれた、またはミップマップ生成済みのイメージデータ</returns>
		DirectX::ScratchImage LoadTextureMemory(const void* data, size_t byteSize);

		/// <summary>RGBA のピクセル列を1枚の絵にします</summary>
		static DirectX::ScratchImage MakeImageFromPixels(const void* rgba, uint32_t width, uint32_t height);

		/// <summary>
		/// 読み込み済みのイメージからGPUリソースとSRVを作成し、管理用コンテナに登録します。
		/// </summary>
		/// <param name="key">キャッシュ用の一意な識別名</param>
		/// <param name="mipImages">登録するイメージデータ</param>
		/// <returns>テクスチャを識別する一意のハンドル(インデックス)</returns>
		uint32_t RegisterTexture(const std::string& key, const DirectX::ScratchImage& mipImages);

		/// <summary>
		/// メタデータに基づいて、GPU上のデフォルトヒープにテクスチャリソースを作成します。
		/// </summary>
		/// <param name="metadata">テクスチャの解像度やフォーマット情報</param>
		/// <returns>作成されたID3D12ResourceへのComPtr</returns>
		Microsoft::WRL::ComPtr<ID3D12Resource> CreateTextureResource(const DirectX::TexMetadata& metadata);

		/// <summary>
		/// 中間バッファを介して、GPUのデフォルトヒープへテクスチャデータをアップロード(転送)します。
		/// </summary>
		/// <param name="texture">転送先となるデフォルトヒープのリソース</param>
		/// <param name="mipImages">転送元となるイメージデータ</param>
		/// <remarks>中間(アップロード)バッファは GPU が読み終わったら自動で手放します（ReleaseAfterGpu）</remarks>
		void UploadTextureData(
			GpuResource& texture,
			const DirectX::ScratchImage& mipImages);

	private:
		/// <summary>DirectXの基盤コンテキスト</summary>
		GraphicsDevice* graphicsDevice_ = nullptr;

		/// <summary>
		/// 1つのテクスチャに関する各種リソースやハンドルをまとめた内部構造体
		/// </summary>
		struct TextureData {
			/// <summary>GPU側のテクスチャリソース本体 (Default Heap)</summary>
			GpuResource resource;
			/// <summary>GraphicsDevice内で割り当てられたSRVインデックス</summary>
			uint32_t srvIndex;
			/// <summary>CPU側記述子ハンドル</summary>
			D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle;
			/// <summary>GPU側記述子ハンドル（描画コマンド用）</summary>
			D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle;

			/// <summary>元の絵の大きさ（ピクセル）。縦横比を取るために覚えておく</summary>
			uint32_t width = 0;
			uint32_t height = 0;

			/// <summary>エンジンの素材か。true ならゲームを片付けても残す</summary>
			bool persistent = false;
		};

		/// <summary>ファイルパスとハンドルを結びつける二重読み込み防止用マップ</summary>
		std::unordered_map<std::string, uint32_t> textureHandleMap_;

		/// <summary>読み込み済みのテクスチャデータを一括管理する配列</summary>
		std::vector<TextureData> textures_;

		/// <summary>手放して空いた枠。次の読み込みで使い回す</summary>
		std::vector<uint32_t> freeSlots_;
	};
}