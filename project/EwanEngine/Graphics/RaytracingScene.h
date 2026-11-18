#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>

#include <d3d12.h>
#include <wrl.h>

#include "Math/MyMath.h"

namespace EwanEngine {
	class Model;

	/// <summary>
	/// レイトレ（DXR 1.1 のインライン RayQuery）で光線を当てる相手の木（加速構造）を作ります。
	/// </summary>
	/// <remarks>
	/// - **BLAS**（形1つぶんの木）: 形が変わらないモデルは、同じ頂点のバッファで1つを共有して1回だけ作る。
	///   スキニングで形が変わるモデルは、そのモデル専用に毎フレーム作り直す。
	/// - **TLAS**（シーン全体の木）: BLAS をワールド行列で並べたもの。物が動くので毎フレーム作り直す。
	/// - GPU は最大2フレーム遅れて描いているので、毎フレーム作り直す物（TLAS・動く BLAS）はフレームの枠ごとに持つ。
	///   捨てるのは `ReleaseAfterGpu`。
	/// - DXR 1.1 が使えない GPU では何もせず 0 を返す（影なしで描く）。
	/// </remarks>
	class RaytracingScene {
	public:
		struct Instance {
			const Model* model = nullptr;
			const MyMath::Matrix4x4* world = nullptr;
		};

		RaytracingScene() = default;
		RaytracingScene(const RaytracingScene&) = delete;
		RaytracingScene& operator=(const RaytracingScene&) = delete;
		~RaytracingScene();

		/// <summary>今記録しているコマンドリストに BLAS と TLAS を作る命令を積みます。TLAS の GPU の番地（作れなければ 0）</summary>
		D3D12_GPU_VIRTUAL_ADDRESS Build(std::span<const Instance> instances);

	private:
		struct Buffer {
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			uint64_t size = 0;
		};
		struct Blas {
			Buffer result;
			/// <summary>材料の頂点のバッファ。持っておくと、そのバッファが捨てられて同じ番地に別の物が来ることがない</summary>
			Microsoft::WRL::ComPtr<ID3D12Resource> vertexBuffer;
			Microsoft::WRL::ComPtr<ID3D12Resource> indexBuffer;
			/// <summary>最後に使った回（しばらく使われなければ捨てる）</summary>
			uint64_t lastUsed = 0;
		};
		/// <summary>形が変わるモデルの BLAS。フレームの枠ごと</summary>
		struct DynamicBlas {
			std::array<Buffer, 2> result;
			std::array<Buffer, 2> scratch;
			uint64_t lastUsed = 0;
		};

		/// <summary>大きさが足りなければ作り直す（前の物は GPU が使い終わってから捨てる）</summary>
		static void Ensure(Buffer& buffer, uint64_t size, bool accelerationStructure);

		std::unordered_map<ID3D12Resource*, Blas> staticBlas_;
		std::unordered_map<const Model*, DynamicBlas> dynamicBlas_;
		std::array<Buffer, 2> tlas_;
		std::array<Buffer, 2> tlasScratch_;
		uint64_t buildCount_ = 0;
	};
}
