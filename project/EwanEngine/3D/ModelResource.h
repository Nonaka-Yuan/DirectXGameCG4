#pragma once
#include <memory>
#include <string>
#include <vector>

#include <d3d12.h>
#include <wrl.h>

#include "Model.h"
#include "Animation/Skeleton.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	/// <summary>
	/// 1つのモデルファイルにつき1つだけ存在する、体数によらない共有データ。
	/// </summary>
	/// <remarks>
	/// Model は「1体ぶんのインスタンス状態」（現在のポーズ・アニメ再生時刻・スキニング結果・色）
	/// だけを持ち、頂点やウェイトのように全個体で同じものはここに集約します。
	///
	/// 分離しないと、敵をN体出したときに頂点バッファもウェイトバッファもSRV枠もN倍になります。
	/// 特にSRVヒープは128枠しかないので、ウェーブ制で敵を沸かせ続けると先に枯渇します。
	///
	/// 生存管理は Model 側の shared_ptr。全部の Model が死ねばGPUリソースも解放されるよう、
	/// キャッシュは weak_ptr で持っています（シーンを跨いでVRAMを掴みっぱなしにしないため）。
	/// </remarks>
	struct ModelResource {
		/// <summary>サブメッシュの「形状とテクスチャ」。マテリアル定数バッファはインスタンス側が持ちます。</summary>
		struct SubMeshInfo {
			std::string name;
			uint32_t indexOffset = 0;
			uint32_t indexCount = 0;
			uint32_t textureHandle = 0;
			MyMath::Vector3 uvScale = { 1.0f, 1.0f, 1.0f };
			/// <summary>PBR の値（テクスチャの中身は下のハンドル）</summary>
			PbrMaterialData pbr;
			/// <summary>PBR のテクスチャ。無ければ kNoTexture</summary>
			uint32_t metallicRoughnessTexture = kNoTexture;
			uint32_t normalTexture = kNoTexture;
			uint32_t emissiveTexture = kNoTexture;
			uint32_t occlusionTexture = kNoTexture;
		};
		static constexpr uint32_t kNoTexture = UINT32_MAX;

		// --- GPUリソース（共有） ---

		/// <summary>バインドポーズの頂点。スキニングの入力であって、書き換わることはありません</summary>
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView{};

		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource;
		D3D12_INDEX_BUFFER_VIEW indexBufferView{};

		/// <summary>頂点ごとのウェイトとジョイント番号。スキン付きモデルのみ</summary>
		Microsoft::WRL::ComPtr<ID3D12Resource> influenceResource;
		D3D12_VERTEX_BUFFER_VIEW influenceBufferView{};

		/// <summary>スキニングCSの入力SRV。共有なのでインスタンスは確保も解放もしません</summary>
		uint32_t inputVertexSrvIndex = 0;
		uint32_t influenceSrvIndex = 0;
		D3D12_GPU_DESCRIPTOR_HANDLE inputVertexSrvHandle{};
		D3D12_GPU_DESCRIPTOR_HANDLE influenceSrvHandle{};

		// --- CPUデータ（インスタンス生成の種） ---

		/// <summary>読んだ元の頂点とインデックス（Model::LoadModelFile のキャッシュ。アプリが終わるまで生きる）。エディタのクリックの当たりに使う</summary>
		const ModelData* source = nullptr;

		/// <summary>初期姿勢のノード階層。インスタンスはこれを複製して自分のポーズとして動かします</summary>
		Node bindPoseRoot;

		/// <summary>bindPoseRoot から構築した初期スケルトン。同上</summary>
		Skeleton bindPoseSkeleton;

		/// <summary>ジョイントごとのバインドポーズ逆行列</summary>
		std::vector<MyMath::Matrix4x4> inverseBindPoseMatrices;

		std::vector<SubMeshInfo> subMeshes;

		/// <summary>単一メッシュ時のテクスチャ（サブメッシュ未使用時に使われます）</summary>
		uint32_t textureHandle = 0;

		/// <summary>マテリアルに書かれていたUVスケール。インスタンスの初期値として使います</summary>
		MyMath::Vector3 baseUvScale = { 1.0f, 1.0f, 1.0f };

		uint32_t vertexCount = 0;
		uint32_t indexCount = 0;
		bool hasSkeleton = false;

		// --- 作る・探す・捨てる ---
		~ModelResource();

		/// <summary>キャッシュ済みの共有リソースを探します。無ければ nullptr。</summary>
		/// <param name="key">"ディレクトリ/ファイル名" 形式のキャッシュキー</param>
		static std::shared_ptr<ModelResource> Find(const std::string& key);

		/// <summary>解析済みのモデルデータから共有リソースを構築し、キャッシュに登録します。</summary>
		/// <param name="key">"ディレクトリ/ファイル名" 形式のキャッシュキー</param>
		/// <param name="modelData">Model::LoadModelFile が返した解析結果</param>
		static std::shared_ptr<ModelResource> Build(const std::string& key, const ModelData& modelData);

		/// <summary>期限切れのキャッシュ項目を掃除します（アプリ終了時に1度）。</summary>
		static void Finalize();
	};
}
