#pragma once
#include <array>
#include <memory>
#include <cstdint>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/FrameConstant.h"
#include "Graphics/GpuResource.h"
#include "3D/Camera.h"
#include "Math/MyMath.h"
#include "Graphics/GraphicsPipeline.h"

namespace EwanEngine {

	// GPU(Compute Shader)側で更新することを前提としたパーティクルシステム。
	// Particle2D（CPU側でTransformationMatrixを書き込むインスタンシング方式）とは別系統。
	//
	// 現状: EmitterSphereの射出タイミングに応じてEmitParticle.CS.hlslで射出し、
	// 続けてUpdateParticle.CS.hlslでtranslate移動・寿命に応じたalpha減衰を行うところまで実装済み。
	class GPUParticle {
	public:
		// --- GPU に送る形（HLSL 側と並びをそろえる） ---
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
		};

		struct Particle {
			MyMath::Vector3 translate;
			MyMath::Vector3 scale;
			float lifeTime = 0.0f;
			MyMath::Vector3 velocity;
			float currentTime = 0.0f;
			MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		};
		static_assert(sizeof(Particle) == 60, "GPUParticle::Particle のレイアウトがHLSL側と一致していません");

		struct EmitterSphere {
			MyMath::Vector3 translate;
			float radius;
			uint32_t count;
			float frequency;
			float frequencyTime;
			uint32_t emit;

			// 見た目の幅を持たせるためのmin/maxレンジ。
			// ConstantBufferとして送るので、16バイト境界をまたぐVector3の後には
			// 明示的にpaddingを入れてHLSL側のcbufferパッキングと一致させている。
			// 注意: ここに書いてあるデフォルト値は「Mapしたポインタへの直接書き込み」では
			// 反映されない（コンストラクタが走らないため）。実際の初期値は
			// GPUParticle::CreateEmitterResource() で明示的に代入している。
			MyMath::Vector3 minScale = { 0.1f, 0.1f, 0.1f };
			float padScale0 = 0.0f;
			MyMath::Vector3 maxScale = { 0.3f, 0.3f, 0.3f };
			float padScale1 = 0.0f;

			MyMath::Vector3 minVelocity = { -0.02f, -0.02f, -0.02f };
			float padVelocity0 = 0.0f;
			MyMath::Vector3 maxVelocity = { 0.02f, 0.02f, 0.02f };
			float padVelocity1 = 0.0f;

			float minLifeTime = 0.5f;
			float maxLifeTime = 1.5f;
			std::array<float, 2> padLifeTime = { 0.0f, 0.0f };

			MyMath::Vector3 minColor = { 1.0f, 1.0f, 1.0f };
			float padColor0 = 0.0f;
			MyMath::Vector3 maxColor = { 1.0f, 1.0f, 1.0f };
			float padColor1 = 0.0f;
		};
		static_assert(sizeof(EmitterSphere) == 144, "GPUParticle::EmitterSphere のレイアウトがHLSL側(cbuffer)と一致していません");

		// b0 : PerView（gPerView）
		struct PerView {
			MyMath::Matrix4x4 viewProjection;
			MyMath::Matrix4x4 billboardMatrix;
		};

		struct PerFrame {
			float time;
			float deltaTime;
			uint32_t emitCount = 0;
		};

		// b0(PS) : Material（描画確認用に最低限だけ用意）
		struct Material {
			MyMath::Vector4 color;
			MyMath::Matrix4x4 uvTransform;
		};

		/// <summary>
		/// b3(UpdateParticle.CS) : 寿命に沿った大きさと色の変化。
		/// </summary>
		/// <remarks>
		/// **開始時の値を覚えずに済ませるため、毎フレーム掛ける／寄せる形にしています。**
		/// Particle構造体にstartScaleやstartColorを足すとレイアウトが太り、
		/// EmitParticle.CS / UpdateParticle.CS / GPUParticle.VS の3つを揃え直すことになります。
		/// </remarks>
		struct LifeCurve {
			/// <summary>寿命の終わりに向かって寄っていく色</summary>
			MyMath::Vector3 endColor = { 1.0f, 1.0f, 1.0f };
			/// <summary>1フレームあたり endColor へ寄せる割合。0で色は変わらない</summary>
			float colorRate = 0.0f;
			/// <summary>1フレームあたりの大きさの倍率。1で変わらない</summary>
			float scalePerFrame = 1.0f;
			std::array<float, 3> padding = { 0.0f, 0.0f, 0.0f };
		};
		static_assert(sizeof(LifeCurve) == 32, "GPUParticle::LifeCurve のレイアウトがHLSL側(cbuffer)と一致していません");

		// --- 作る・更新・描画 ---
		static std::unique_ptr<GPUParticle> Create(uint32_t textureHandle, uint32_t maxParticleCount = 1024);
		void Initialize(uint32_t textureHandle, uint32_t maxParticleCount);

		uint32_t GetMaxParticleCount() const { return maxParticleCount_; }

		// CPU側: Emitterの射出タイミング更新（frequencyTimeの加算とemitフラグの判定）
		// GPU側: EmitParticle.CS.hlsl（射出） → UpdateParticle.CS.hlsl（移動・寿命更新）を
		//        UAVバリアを挟んで連続ディスパッチする
		void Update();

		void Draw(const Camera& camera);

		/// <summary>
		/// 出ている粒を全部消します。
		/// </summary>
		/// <remarks>
		/// **やり直し（リセット）用です。** 粒はGPU上にしか無いので、初期化と同じ
		/// コンピュートシェーダを撃ち直してフリーリストごと巻き戻します。
		/// 発生タイマーと待機中のバーストもここで落とします
		/// （消した直後に溜まっていたぶんが出ると、消えていないように見えるため）。
		///
		/// メインループの中から呼ぶ前提です（`gParticles` が
		/// NON_PIXEL_SHADER_RESOURCE で待っている状態を想定しています）。
		/// </remarks>
		void Clear();

		// --- 見た目の設定 ---
		void SetTextureHandle(uint32_t textureHandle) { textureHandle_ = textureHandle; }
		void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }

		// --- Emitterの見た目・挙動を調整するための設定用API ---
		void SetEmitCount(uint32_t count) {
			defaultEmitCount_ = count;
			if (emitterData_) emitterData_->count = count;
		}
		void SetEmitFrequency(float frequency) { if (emitterData_) emitterData_->frequency = frequency; }
		void SetEmitPosition(const MyMath::Vector3& position) { if (emitterData_) emitterData_->translate = position; } // 発生位置（球の中心）
		void SetEmitRadius(float radius) { if (emitterData_) emitterData_->radius = radius; } // 発生範囲の半径

		void SetScaleRange(const MyMath::Vector3& minScale, const MyMath::Vector3& maxScale) {
			if (emitterData_) { emitterData_->minScale = minScale; emitterData_->maxScale = maxScale; }
		}
		void SetVelocityRange(const MyMath::Vector3& minVelocity, const MyMath::Vector3& maxVelocity) {
			if (emitterData_) { emitterData_->minVelocity = minVelocity; emitterData_->maxVelocity = maxVelocity; }
		}
		void SetLifeTimeRange(float minLifeTime, float maxLifeTime) {
			if (emitterData_) { emitterData_->minLifeTime = minLifeTime; emitterData_->maxLifeTime = maxLifeTime; }
		}
		void SetColorRange(const MyMath::Vector3& minColor, const MyMath::Vector3& maxColor) {
			if (emitterData_) { emitterData_->minColor = minColor; emitterData_->maxColor = maxColor; }
		}

		/// <summary>
		/// 寿命に沿った大きさの変化。1フレームあたりの倍率です。
		/// </summary>
		/// <remarks>
		/// 1未満で縮み、1より大きいと広がります。掛け算が積み重なるので、
		/// 0.9でも寿命0.3秒（18フレーム）なら 0.15倍まで縮みます。
		/// </remarks>
		void SetScalePerFrame(float rate) { if (lifeCurveData_) { lifeCurveData_->scalePerFrame = rate; } }

		/// <summary>寿命に沿った色の変化。endColor へ1フレームあたり rate の割合で寄せます。</summary>
		void SetEndColor(const MyMath::Vector3& endColor, float rate) {
			if (lifeCurveData_) { lifeCurveData_->endColor = endColor; lifeCurveData_->colorRate = rate; }
		}

		// --- 発生モードの制御 ---
		// trueの間だけfrequency間隔で自動発生し続ける（デフォルトtrue＝これまでの挙動）。
		// falseにするとfrequencyTimeの蓄積も止まり、発生も止まる。
		void SetActive(bool active) { isActive_ = active; }
		bool IsActive() const { return isActive_; }

		// 頻度タイマーを無視して、次のUpdate()で1回だけ即座に発生させる（単発バースト）。
		// countを省略した場合はSetEmitCount()で設定した値を使う。
		void Emit() { Emit(defaultEmitCount_); }
		void Emit(uint32_t count) {
			pendingBurst_ = true;
			pendingBurstCount_ = count;
		}

		// --- 作る・壊す ---
		GPUParticle() = default;
		/// <summary>確保したSRV/UAVの枠（4つ）を返します</summary>
		~GPUParticle();

	private:
		// --- GPU の入れ物を作る ---
		void CreateVertexResource();
		void CreateParticleResource();
		void CreateParticleUAV();
		void CreateParticleSRV();
		void CreatePerViewResource();
		void CreateMaterialResource();
		void CreateEmitterResource();
		void CreatePerFrameResource();
		void CreateLifeCurveResource();

		// 現在何個射出したか（空いているindex）を管理するFreeList関連リソース
		// (gFreeListIndex: u1 のスタックポインタ, gFreeList: u2 のスタック本体)
		void CreateFreeListResources();

		// DEFAULTヒープはCPUから書き込めないため、Compute Shaderを
		// ディスパッチしてGPU上でパーティクルの初期値(scale, color等)を書き込む。
		// 生成直後でも Clear() からの撃ち直しでも呼べる（前の状態は GpuResource が覚えている）
		void InitializeParticlesOnGPU();

		// --- 更新 ---
		void UpdatePerViewData(const Camera& camera);
		void UpdateEmitterData();

		// EmitterSphereのemitフラグを見て、GPU上でcount分のParticleに
		// 初期値を書き込む（射出処理）Compute Shaderをディスパッチする。
		void EmitParticleOnGPU();

		// Particleごとのtranslate/currentTime/alphaを更新する（移動処理）
		// Compute Shaderをディスパッチする。
		void UpdateParticleOnGPU();

		// EmitParticle→UAVバリア→UpdateParticle の順でディスパッチする。
		// gParticlesはUNORDERED_ACCESS状態のまま2つのCSで連続して読み書きするため、
		// 状態遷移(Transition)は最初と最後の1回ずつで済み、間はUAVバリアのみでよい。
		void DispatchParticleComputeShaders();

	private:
		uint32_t textureHandle_ = 0;
		uint32_t maxParticleCount_ = 1024; // Create()で指定した、このインスタンスが扱う最大パーティクル数
		BlendMode blendMode_ = BlendMode::kAdd;

		uint32_t vertexCount_ = 6; // インデックスバッファを使わず6頂点で1枚の板ポリを構成

		// 頂点
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

		// パーティクル本体（DEFAULTヒープ、UAV+SRV両対応）
		GpuResource particleResource_;
		uint32_t particleUavIndex_ = 0; // GPU初期化Compute Shader用（u0）。将来の毎フレーム更新にも流用予定
		uint32_t particleSrvIndex_ = 0; // VSからの読み取り用（t0）
		D3D12_GPU_DESCRIPTOR_HANDLE particleUavHandleGPU_{};
		D3D12_GPU_DESCRIPTOR_HANDLE particleSrvHandleGPU_{};

		// PerView（カメラ行列）
		FrameConstant<PerView> perViewConstant_;
		PerView* perViewData_ = nullptr;

		// Material（最低限の白色マテリアル）
		FrameConstant<Material> materialConstant_;
		Material* materialData_ = nullptr;

		// Emitter（球状射出範囲。CBufferとしてUploadHeapに作成）
		FrameConstant<EmitterSphere> emitterConstant_;
		EmitterSphere* emitterData_ = nullptr;

		// 発生モード制御（CPU側のみで完結する状態）
		bool isActive_ = true;             // falseの間はループ発生を止める
		bool pendingBurst_ = false;        // 単発バーストの予約フラグ
		uint32_t pendingBurstCount_ = 0;   // 単発バースト時に使うcount
		uint32_t defaultEmitCount_ = 10;   // ループ発生時に使う通常のcount（SetEmitCountで更新）

		FrameConstant<PerFrame> perFrameConstant_;
		PerFrame* perFrameData_ = nullptr;

		// 寿命に沿った大きさと色の変化（UpdateParticle.CS の b3）
		FrameConstant<LifeCurve> lifeCurveConstant_;
		LifeCurve* lifeCurveData_ = nullptr;

		// FreeList（死んでいる=未使用のParticleのIndexをスタックとして管理する。
		// DEFAULTヒープ、UAVのみ、Compute Shaderからしか使わない）
		GpuResource freeListIndexResource_; // u1: int32_t 1個（スタックポインタ）
		uint32_t freeListIndexUavIndex_ = 0;
		D3D12_GPU_DESCRIPTOR_HANDLE freeListIndexUavHandleGPU_{};

		GpuResource freeListResource_;      // u2: uint32_t × kMaxParticleCount（スタック本体）
		uint32_t freeListUavIndex_ = 0;
		D3D12_GPU_DESCRIPTOR_HANDLE freeListUavHandleGPU_{};
	};

}