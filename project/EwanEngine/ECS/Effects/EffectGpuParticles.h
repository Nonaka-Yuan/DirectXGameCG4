#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <d3d12.h>
#include <wrl.h>

#include "EffectInstance.h"
#include "Graphics/GpuResource.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	struct EffectAsset;
	struct EffectCamera;
	struct ModelData;

	/// <summary>
	/// GPU で動かす粒（"simulation": "gpu"）。全部のエフェクトの粒を1つのプールで、コンピュートシェーダが動かす。`docs/design/effects.md`
	/// </summary>
	/// <remarks>
	/// - **更新の側（EffectSystem::Update）は頼みを覚えるだけで、GPU に触らない。** 計算は全部 `Draw` の頭で、更新1回ごとに「出す → 動かす」を順に流す
	///   （1回の描画に更新が2回あっても、同じ刻みで動く。止まっている間は何もしない）。
	/// - 粒は `slot`（ノードの表の番号）を持ち、ノードの値は毎回の描画でフレームのリングへ写す。読み直しで古くなったノードは、粒が消えるまで表に残す。
	/// - 描くのは、生きている粒のうち画面に入る物だけ（数は GPU が決める。ExecuteIndirect）。半透明は距離の箱で奥から並べる。絵は SRV のヒープの番号で引く。
	/// - 粒の場所は CPU から読めない（見た目だけ）。読めるのは生きている数だけで、少し遅れる。
	/// - EffectDrawer が1つ持つ（ゲームの絵とプレビューで別のプール）。捨てるときは DeferDelete（GPU が使い終わってから）。
	/// </remarks>
	class EffectGpuParticles {
	public:
		/// <summary>プールの大きさ。超えた分は出ない（ログに1回）</summary>
		static constexpr uint32_t kMaxParticles = 1u << 18;

		// --- 作る・壊す ---
		EffectGpuParticles();
		~EffectGpuParticles();
		EffectGpuParticles(const EffectGpuParticles&) = delete;
		EffectGpuParticles& operator=(const EffectGpuParticles&) = delete;

		// --- 更新の側（頼みを覚えるだけ） ---
		/// <summary>shape の "model" で使う形の表面に点を撒いて覚える（名前ごとに1回）</summary>
		void AddModelPoints(const std::string& name, const ModelData& data);

		/// <summary>出す頼みを受け取る。textureIndex は絵の SRV のヒープの番号</summary>
		void AddEmit(const std::shared_ptr<const EffectAsset>& asset, const EffectInstance::GpuEmit& emit, uint32_t textureIndex);
		/// <summary>更新1回の区切り。時間の流れごとの進んだフレーム</summary>
		void EndStep(float gameFrames, float ignoreHitStopFrames, float unscaledFrames);
		/// <summary>全部消す（次の Draw で）</summary>
		void Clear();
		/// <summary>エディタの目のアイコン。hiddenNodes の番号のノードを描かない</summary>
		void SetHidden(const EffectAsset& asset, const std::vector<bool>* hiddenNodes);

		// --- 描画 ---
		/// <summary>たまった計算を流して、描く。描画先とビューポートを設定してから呼ぶ</summary>
		void Draw(const EffectCamera& camera);

		/// <summary>生きている粒の数（GPU から読むので2フレームくらい遅れる）</summary>
		uint32_t GetAlive() const { return alive_; }

	private:
		// --- 中で使う型（中身は .cpp） ---
		struct EmitRecordGpu;
		struct NodeParamsGpu;
		struct DrawParamsGpu;
		/// <summary>ノード1つぶんの表の行</summary>
		struct Slot;
		/// <summary>更新1回ぶんの計算</summary>
		struct Step;

		// --- 内部の道具 ---
		uint32_t FindOrAddSlot(const std::shared_ptr<const EffectAsset>& asset, uint32_t node, uint32_t textureIndex);
		void CreateResources();
		void CreatePipelines();
		void ReadCounters();

		// --- GPU の物 ---
		GpuResource particles_;
		std::array<GpuResource, 2> aliveLists_;
		GpuResource deadList_;
		GpuResource counters_;
		GpuResource drawAdd_;
		GpuResource drawNormal_;
		GpuResource normalRaw_;
		GpuResource sortKeys_;
		GpuResource histogram_;
		GpuResource args_;
		/// <summary>生きている数を読む（フレームの枠ごと）</summary>
		std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 2> readbacks_;
		std::array<bool, 2> readbackUsed_{};
		/// <summary>モデルの表面の点（書き足すだけで上書きしない。GPU が読んでいても壊れない）</summary>
		Microsoft::WRL::ComPtr<ID3D12Resource> pointsBuffer_;
		void* pointsMapped_ = nullptr;
		uint32_t pointsUsed_ = 0;
		std::map<std::string, std::pair<uint32_t, uint32_t>> modelPoints_;

		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> housekeeping_;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> emit_;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> simulate_;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> cull_;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> scatter_;
		Microsoft::WRL::ComPtr<ID3D12CommandSignature> dispatchSignature_;
		Microsoft::WRL::ComPtr<ID3D12CommandSignature> drawSignature_;

		// --- CPU の物 ---
		std::vector<Slot> slots_;
		std::map<std::pair<const EffectAsset*, uint32_t>, uint32_t> slotIndex_;
		std::vector<Step> steps_;
		std::vector<EmitRecordGpu> pendingEmits_;
		/// <summary>時間の流れごとの、始めからの秒</summary>
		std::array<float, 3> times_{};
		/// <summary>今の生きている一覧は aliveLists_ のどちらか</summary>
		uint32_t aliveFlip_ = 0;
		bool needsReset_ = true;
		uint32_t alive_ = 0;
		bool reportedFull_ = false;
	};
}
