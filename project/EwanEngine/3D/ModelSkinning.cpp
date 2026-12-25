// Model のスキニング（GPU で頂点を変形する）。Model.cpp から担当ごとに分けたもの（クラスは同じ）
#include <fstream>
#include <sstream>
#include <cassert>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <numbers>
#include <unordered_map>

#include "Model.h"
#include "Base/FrameTimer.h"
#include "ModelResource.h"
#include "ModelInternal.h"
#include "Base/AssetPath.h"
#include "Graphics/TextureManager.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/ComputePipeline.h"
#include "WorldTransform.h"
#include "3D/Camera.h"
#include "DirectionalLight.h"
#include "PointLight.h"
#include "SpotLight.h"
#include "ObjectColor.h"
#include "PrimitiveDrawer.h"

using namespace MyMath;

namespace EwanEngine {

	//=============================================================================
	// ノードの姿勢
	//=============================================================================


	// ===== ノードの木をたどってワールド行列を作る =====
	void Model::UpdateNodeRecursive(Node& node, const MyMath::Matrix4x4& parentMatrix) {
		Matrix4x4 localMatrix = node.localMatrix;

		// アニメーションが有効な場合、現在の時間に応じたキーフレーム補間計算を行う
		if (hasAnimation_) {
			auto it = animation_->nodeAnimations.find(node.name);
			if (it != animation_->nodeAnimations.end()) {
				const NodeAnimation& nodeAnimation = it->second;

				Vector3 translate = Animatior::CalculateValue(nodeAnimation.translate.keyframes, animationTime_);
				Quaternion rotate = Animatior::CalculateValue(nodeAnimation.rotate.keyframes, animationTime_);
				Vector3 scale = Animatior::CalculateValue(nodeAnimation.scale.keyframes, animationTime_);

				Matrix4x4 matScale = MakeScaleMatrix(scale);
				Matrix4x4 matRotate = MakeRotateMatrix(rotate);
				Matrix4x4 matTranslate = MakeTranslateMatrix(translate);

				localMatrix = matScale * matRotate * matTranslate;
			}
		}

		// 行ベクトルの決まり（v * M）なので、自分の行列の右に親のワールド行列を掛ける
		node.worldMatrix = localMatrix * parentMatrix;

		// 子ノードへ再帰的に行列を伝播
		for (auto& child : node.children) {
			UpdateNodeRecursive(child, node.worldMatrix);
		}
	}

	//=============================================================================
	// スキニングの準備
	//=============================================================================


	// ===== 1体ぶんのパレットを作る =====
	SkinCluster Model::CreateInstanceSkinCluster() {
		assert(resource_ && resource_->hasSkeleton);

		auto* graphicsDevice = GraphicsDevice::GetInstance();
		SkinCluster skinCluster;

		const size_t jointCount = skeleton_.joints.size();

		// 1. palette用のResourceを確保。ここだけは体ごとに違う姿勢が入るので共有できない。
		//    GPU が前のフレームの姿勢を読んでいる間に次の姿勢を書けるよう、フレームの数だけ持つ
		for (auto& copy : skinCluster.palettes) {
			copy.resource = graphicsDevice->CreateBufferResource(sizeof(WellForGPU) * jointCount);
			WellForGPU* mapped = nullptr;
			copy.resource->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
			copy.mapped = { mapped, jointCount };
			copy.srvIndex = graphicsDevice->AllocateSrvIndex();
			graphicsDevice->CreateBufferSRV(copy.resource.Get(), copy.srvIndex, static_cast<UINT>(jointCount), sizeof(WellForGPU));
			copy.srvHandle = { graphicsDevice->GetSrvCPUHandle(copy.srvIndex), graphicsDevice->GetSrvGPUHandle(copy.srvIndex) };
		}
		skinCluster.SelectFrame(graphicsDevice->GetFrameIndex());

		// 2. 逆バインド行列はジョイント数ぶんの小さな配列なので複製で済ませる。
		//    頂点ウェイトのバッファは resource_ が持ったままで、ここには持ち込まない
		skinCluster.inverseBindPoseMatrices = resource_->inverseBindPoseMatrices;

		return skinCluster;
	}

	// ===== 変形した頂点の書き込み先を作る =====
	void Model::InitializeComputeSkinning() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// ①② 入力（バインドポーズ頂点・ウェイト）のSRVは ModelResource が1組だけ作って共有する。
		//     ここで体数ぶん作ると、敵を増やしたときにSRVヒープを一番食うのがこの2つになる

		// ③ 出力先（UAV）。中身はVertexDataと同じレイアウト。
		//    スキニング結果は体ごとに違うので、これだけは個別に確保する
		// UAV のバッファは COMMON で作られる（前の状態は GpuResource が覚える）
		outputVerticesResource_.Attach(graphicsDevice->CreateUAVBufferResource(sizeof(VertexData) * vertexCount), D3D12_RESOURCE_STATE_COMMON);
		outputUavIndex_ = graphicsDevice->AllocateSrvIndex();
		graphicsDevice->CreateBufferUAV(outputVerticesResource_.Get(), outputUavIndex_, vertexCount, sizeof(VertexData));

		outputVertexBufferView_.BufferLocation = outputVerticesResource_.Get()->GetGPUVirtualAddress();
		outputVertexBufferView_.SizeInBytes = sizeof(VertexData) * vertexCount;
		outputVertexBufferView_.StrideInBytes = sizeof(VertexData);

		// ④ SkinningInformation（頂点数を渡すだけの小さなCB）
		skinningInfoResource_ = graphicsDevice->CreateBufferResource(sizeof(SkinningInformation));
		skinningInfoResource_->Map(0, nullptr, reinterpret_cast<void**>(&skinningInfoData_));
		skinningInfoData_->numVertices = vertexCount;
	}

	//=============================================================================
	// スキニングの実行
	//=============================================================================


	// ===== コンピュートシェーダで頂点を変形する =====
	void Model::DispatchSkinning() {
		// --- 書き込み先にしてパイプラインを積む ---
		auto* commandList = GraphicsDevice::GetInstance()->GetCommandList();

		// 書き込み先（UAV）にする。前の状態（初回は COMMON、2回目からは頂点バッファ）は覚えてある
		TransitionNow(commandList, outputVerticesResource_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

		// パイプラインステートの設定
		commandList->SetComputeRootSignature(ComputePipeline::GetInstance()->GetRootSignature(ComputePipelineType::kSkinning));
		commandList->SetPipelineState(ComputePipeline::GetInstance()->GetPipelineState(ComputePipelineType::kSkinning));

		std::array<ID3D12DescriptorHeap*, 1> descriptorHeaps = { GraphicsDevice::GetInstance()->GetSrvHeap() };
		commandList->SetDescriptorHeaps(static_cast<UINT>(descriptorHeaps.size()), descriptorHeaps.data());

		// --- 入力と出力をつないで走らせる ---
		// リソースのバインド。t1/t2 は共有リソース側のSRVをそのまま指す
		commandList->SetComputeRootDescriptorTable(0, skinCluster_.paletteSrvHandle.second); // t0
		commandList->SetComputeRootDescriptorTable(1, resource_->inputVertexSrvHandle);       // t1
		commandList->SetComputeRootDescriptorTable(2, resource_->influenceSrvHandle);         // t2
		commandList->SetComputeRootDescriptorTable(3, GraphicsDevice::GetInstance()->GetSrvGPUHandle(outputUavIndex_)); // u0
		commandList->SetComputeRootConstantBufferView(4, skinningInfoResource_->GetGPUVirtualAddress());

		// スキニング用のスレッドグループ数を計算してディパッチを実行
		// 1グループ 1024 スレッド（シェーダの numthreads と同じ）。端数も1グループにするため切り上げる
		uint32_t threadGroupCount = (vertexCount + 1023) / 1024;
		commandList->Dispatch(threadGroupCount, 1, 1);

		// --- 頂点バッファとして読める状態に戻す ---
		// UAV書き込み完了 → 頂点バッファとして読める状態に戻す（1回のバリアにまとめて出す）。
		// レイトレの BLAS もこの頂点から作るので、BLAS の材料として読める状態（NON_PIXEL_SHADER_RESOURCE）も一緒に付ける
		BarrierBatch barriers;
		barriers.Uav(outputVerticesResource_);
		barriers.Transition(outputVerticesResource_,
			D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		barriers.Flush(commandList);
	}

}
