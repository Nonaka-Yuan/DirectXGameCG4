#include "GPUParticle.h"
#include "base/DirectXCommon.h"
#include "Base/FrameTimer.h"
#include "Graphics/TextureManager.h"
#include "Graphics/ComputePipeline.h"
#include <cassert>

using namespace MyMath;

namespace EwanEngine {

	GPUParticle::~GPUParticle() {
		// 返さないと、ゲームを作り直すたびに1024枠のヒープが一方通行で埋まります。
		// 0（未確保）は FreeSrvIndex が予約枠として無視します
		if (DirectXCommon* dxCommon = DirectXCommon::GetInstance()) {
			dxCommon->FreeSrvIndex(particleUavIndex_);
			dxCommon->FreeSrvIndex(particleSrvIndex_);
			dxCommon->FreeSrvIndex(freeListIndexUavIndex_);
			dxCommon->FreeSrvIndex(freeListUavIndex_);
		}
	}

	std::unique_ptr<GPUParticle> GPUParticle::Create(uint32_t textureHandle, uint32_t maxParticleCount) {
		auto particle = std::make_unique<GPUParticle>();
		particle->Initialize(textureHandle, maxParticleCount);
		return particle;
	}

	void GPUParticle::Initialize(uint32_t textureHandle, uint32_t maxParticleCount) {
		textureHandle_ = textureHandle;
		maxParticleCount_ = maxParticleCount;

		CreateVertexResource();
		CreateParticleResource();
		CreateParticleUAV();
		CreateParticleSRV();
		CreatePerViewResource();
		CreateMaterialResource();
		CreateEmitterResource();
		CreatePerFrameResource();
		CreateLifeCurveResource();
		CreateFreeListResources();

		// DEFAULTヒープはCPUから直接書き込めないため、GPU上でscale/colorなどの
		// 初期値を設定する。main loop開始前（Initialize内）で1回だけ実行すればよい。
		InitializeParticlesOnGPU(true);
	}

	void GPUParticle::Clear() {
		// 溜まっていた発生タイマーと、まだ出していないバーストを落とす。
		// 粒だけ消してもここが残っていると、次のUpdate()で出てきてしまう
		if (emitterData_ != nullptr) {
			emitterData_->frequencyTime = 0.0f;
			emitterData_->emit = 0;
		}
		pendingBurst_ = false;
		pendingBurstCount_ = 0;

		// 粒とフリーリストをGPU上で初期状態へ戻す
		InitializeParticlesOnGPU(false);
	}

	void GPUParticle::CreateVertexResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		vertexResource_ = dxCommon->CreateBufferResource(sizeof(VertexData) * vertexCount_);
		vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
		vertexBufferView_.SizeInBytes = sizeof(VertexData) * vertexCount_;
		vertexBufferView_.StrideInBytes = sizeof(VertexData);

		VertexData* vertexData = nullptr;
		vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));

		// インデックスバッファを使わないので、2枚の三角形を6頂点で直接並べる
		// (0,1,2) と (1,3,2) の並びと同じ
		vertexData[0].position = { -0.5f,  0.5f, 0.0f, 1.0f }; vertexData[0].texcoord = { 0.0f, 1.0f };
		vertexData[1].position = { -0.5f, -0.5f, 0.0f, 1.0f }; vertexData[1].texcoord = { 0.0f, 0.0f };
		vertexData[2].position = { 0.5f,  0.5f, 0.0f, 1.0f }; vertexData[2].texcoord = { 1.0f, 1.0f };

		vertexData[3].position = { -0.5f, -0.5f, 0.0f, 1.0f }; vertexData[3].texcoord = { 0.0f, 0.0f };
		vertexData[4].position = { 0.5f, -0.5f, 0.0f, 1.0f }; vertexData[4].texcoord = { 1.0f, 0.0f };
		vertexData[5].position = { 0.5f,  0.5f, 0.0f, 1.0f }; vertexData[5].texcoord = { 1.0f, 1.0f };

		vertexResource_->Unmap(0, nullptr);
	}

	void GPUParticle::CreateParticleResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		// DEFAULTヒープ + UAV許可フラグ。CPUから直接Mapはできない。
		// 今回は「描画パイプラインが通るか」の確認が目的なので、初期データの
		// アップロード（Upload->Copy）やCompute Shaderでの初期化はまだ行わない。
		// scaleが0（未初期化域はCOMMON状態のゼロクリアに依存）の場合は
		// 何も見えなくて正しい。
		particleResource_ = dxCommon->CreateUAVBufferResource(sizeof(Particle) * maxParticleCount_);
	}

	void GPUParticle::CreateParticleUAV() {
		auto* dxCommon = DirectXCommon::GetInstance();

		particleUavIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferUAV(
			particleResource_.Get(),
			particleUavIndex_,
			maxParticleCount_,
			sizeof(Particle)
		);

		particleUavHandleGPU_ = dxCommon->GetSrvGPUHandle(particleUavIndex_);
	}

	void GPUParticle::CreateParticleSRV() {
		auto* dxCommon = DirectXCommon::GetInstance();

		particleSrvIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferSRV(
			particleResource_.Get(),
			particleSrvIndex_,
			maxParticleCount_,
			sizeof(Particle)
		);

		particleSrvHandleGPU_ = dxCommon->GetSrvGPUHandle(particleSrvIndex_);
	}

	void GPUParticle::CreatePerViewResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		perViewResource_ = dxCommon->CreateBufferResource(sizeof(PerView));
		perViewResource_->Map(0, nullptr, reinterpret_cast<void**>(&perViewData_));

		perViewData_->viewProjection = MakeIdentity4x4();
		perViewData_->billboardMatrix = MakeIdentity4x4();
	}

	void GPUParticle::CreateMaterialResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		materialResource_ = dxCommon->CreateBufferResource(sizeof(Material));
		materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData_));

		materialData_->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData_->uvTransform = MakeIdentity4x4();
	}

	void GPUParticle::CreateEmitterResource() {
		auto* dxCommon = DirectXCommon::GetInstance();

		// CBufferとして送るのでUploadHeapに作成する
		emitterResource_ = dxCommon->CreateBufferResource(sizeof(EmitterSphere));
		emitterResource_->Map(0, nullptr, reinterpret_cast<void**>(&emitterData_));

		emitterData_->count = 10;
		emitterData_->frequency = 0.1f;
		emitterData_->frequencyTime = 0.0f;
		emitterData_->translate = { 0.0f, 0.0f, 0.0f };
		emitterData_->radius = 1.0f;
		emitterData_->emit = 0;

		// Mapしたポインタへの直接書き込みなのでC++側のデフォルトメンバ初期化子は
		// 効かない（コンストラクタが走らない）。min/maxレンジもここで明示的に設定する。
		emitterData_->minScale = { 0.1f, 0.1f, 0.1f };
		emitterData_->maxScale = { 0.3f, 0.3f, 0.3f };
		emitterData_->minVelocity = { -0.02f, -0.02f, -0.02f };
		emitterData_->maxVelocity = { 0.02f, 0.02f, 0.02f };
		emitterData_->minLifeTime = 0.5f;
		emitterData_->maxLifeTime = 1.5f;

		emitterData_->minColor = { 1.0f, 1.0f, 1.0f };
		emitterData_->maxColor = { 1.0f, 1.0f, 1.0f };
	}

	void GPUParticle::CreatePerFrameResource() {
		auto* dxCommon = DirectXCommon::GetInstance();
		perFrameResource_ = dxCommon->CreateBufferResource(sizeof(PerFrame));
		perFrameResource_->Map(0, nullptr, reinterpret_cast<void**>(&perFrameData_));

		perFrameData_->time = 0.0f;
		perFrameData_->deltaTime = kFixedDeltaTime;
		perFrameData_->emitCount = 0;
	}

	void GPUParticle::CreateLifeCurveResource() {
		auto* dxCommon = DirectXCommon::GetInstance();
		lifeCurveResource_ = dxCommon->CreateBufferResource(sizeof(LifeCurve));
		lifeCurveResource_->Map(0, nullptr, reinterpret_cast<void**>(&lifeCurveData_));

		// Mapしたポインタへの書き込みではコンストラクタが走らないので、
		// 「何も起きない」値を明示的に入れておく（EmitterSphereと同じ理由）
		lifeCurveData_->endColor = { 1.0f, 1.0f, 1.0f };
		lifeCurveData_->colorRate = 0.0f;
		lifeCurveData_->scalePerFrame = 1.0f;
		lifeCurveData_->padding[0] = 0.0f;
		lifeCurveData_->padding[1] = 0.0f;
		lifeCurveData_->padding[2] = 0.0f;
	}

	void GPUParticle::CreateFreeListResources() {
		auto* dxCommon = DirectXCommon::GetInstance();

		// gFreeListIndex: int32_t 1個。FreeList(スタック)の現在位置
		freeListIndexResource_ = dxCommon->CreateUAVBufferResource(sizeof(int32_t));
		freeListIndexUavIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferUAV(
			freeListIndexResource_.Get(),
			freeListIndexUavIndex_,
			1,
			sizeof(int32_t)
		);
		freeListIndexUavHandleGPU_ = dxCommon->GetSrvGPUHandle(freeListIndexUavIndex_);

		// gFreeList: uint32_t × maxParticleCount_。死んでいるParticleのIndexを積むスタック本体
		freeListResource_ = dxCommon->CreateUAVBufferResource(sizeof(uint32_t) * maxParticleCount_);
		freeListUavIndex_ = dxCommon->AllocateSrvIndex();
		dxCommon->CreateBufferUAV(
			freeListResource_.Get(),
			freeListUavIndex_,
			maxParticleCount_,
			sizeof(uint32_t)
		);
		freeListUavHandleGPU_ = dxCommon->GetSrvGPUHandle(freeListUavIndex_);
	}

	void GPUParticle::InitializeParticlesOnGPU(bool isFirstTime) {
		auto* dxCommon = DirectXCommon::GetInstance();
		auto* commandList = dxCommon->GetCommandList();

		// COMMON -> UNORDERED_ACCESS（gParticles, gFreeListIndex, gFreeList すべて）。
		// Clear() からの撃ち直しでは、gParticles は Draw() が置いていった
		// NON_PIXEL_SHADER_RESOURCE で待っている。gFreeListIndex/gFreeList は
		// 生成時から UNORDERED_ACCESS のままなので遷移させない
		D3D12_RESOURCE_BARRIER barriers[3] = {};
		barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[0].Transition.pResource = particleResource_.Get();
		barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		barriers[0].Transition.StateBefore = isFirstTime
			? D3D12_RESOURCE_STATE_COMMON
			: D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

		barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[1].Transition.pResource = freeListIndexResource_.Get();
		barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
		barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

		barriers[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[2].Transition.pResource = freeListResource_.Get();
		barriers[2].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		barriers[2].Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
		barriers[2].Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
		commandList->ResourceBarrier(isFirstTime ? 3 : 1, barriers);

		commandList->SetComputeRootSignature(
			ComputePipeline::GetInstance()->GetRootSignature(ComputePipelineType::kGPUParticleInit)
		);
		commandList->SetPipelineState(
			ComputePipeline::GetInstance()->GetPipelineState(ComputePipelineType::kGPUParticleInit)
		);

		// PreDraw()より前（メインループ開始前）に呼ばれるため、まだ
		// ディスクリプタヒープがコマンドリストにセットされていない。
		// SetComputeRootDescriptorTableの前に明示的にセットしておく。
		ID3D12DescriptorHeap* descriptorHeaps[] = { dxCommon->GetSrvHeap() };
		commandList->SetDescriptorHeaps(_countof(descriptorHeaps), descriptorHeaps);

		commandList->SetComputeRootDescriptorTable(0, particleUavHandleGPU_);      // u0
		commandList->SetComputeRootDescriptorTable(1, freeListIndexUavHandleGPU_); // u1
		commandList->SetComputeRootDescriptorTable(2, freeListUavHandleGPU_);      // u2
		commandList->SetComputeRoot32BitConstant(3, maxParticleCount_, 0);         // b2

		// numthreads(1024, 1, 1)なので、1024を超えるmaxParticleCount_にも対応できるよう
		// グループ数を切り上げで計算する
		uint32_t groupCount = (maxParticleCount_ + 1023) / 1024;
		commandList->Dispatch(groupCount, 1, 1);

		// UAV書き込み完了を保証してから状態遷移する
		D3D12_RESOURCE_BARRIER uavBarrier{};
		uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
		uavBarrier.UAV.pResource = particleResource_.Get();
		commandList->ResourceBarrier(1, &uavBarrier);

		// gParticles: UNORDERED_ACCESS -> NON_PIXEL_SHADER_RESOURCE（VSからSRVとして読むため）
		// gFreeListIndex/gFreeList: 今後もCompute Shaderからしか使わないのでUNORDERED_ACCESSのまま維持する
		barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
		barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		commandList->ResourceBarrier(1, &barriers[0]);
	}

	void GPUParticle::UpdatePerViewData(const Camera& camera) {
		if (perViewData_ == nullptr) {
			return;
		}

		perViewData_->viewProjection = Multiply(camera.matView, camera.matProjection);

		// Particle2D::MakeWVPのビルボード抽出と同じロジック
		// (View行列の回転成分だけを取り出したもの)
		Matrix4x4 billboard = MakeIdentity4x4();
		billboard.m[0][0] = camera.matView.m[0][0];
		billboard.m[0][1] = camera.matView.m[1][0];
		billboard.m[0][2] = camera.matView.m[2][0];

		billboard.m[1][0] = camera.matView.m[0][1];
		billboard.m[1][1] = camera.matView.m[1][1];
		billboard.m[1][2] = camera.matView.m[2][1];

		billboard.m[2][0] = camera.matView.m[0][2];
		billboard.m[2][1] = camera.matView.m[1][2];
		billboard.m[2][2] = camera.matView.m[2][2];

		perViewData_->billboardMatrix = billboard;
	}

	void GPUParticle::UpdateEmitterData() {
		if (emitterData_ == nullptr) {
			return;
		}

		// ---- 単発バースト（Emit()呼び出し） ----
		// 頻度タイマーには触れず、このフレームだけemitを立てて即座に消費させる。
		if (pendingBurst_) {
			emitterData_->count = pendingBurstCount_;
			emitterData_->emit = 1;
			pendingBurst_ = false;
			return;
		}

		// バースト直後や前フレームでcountを上書きしていた場合に備えて、
		// 通常時のcountに戻しておく
		emitterData_->count = defaultEmitCount_;

		// ---- Active/非Activeの切り替え ----
		// falseの間はfrequencyTimeの蓄積も止め、再度Activeになったときに
		// 溜まっていた分でいきなり大量発生しないようにする。
		if (!isActive_) {
			emitterData_->emit = 0;
			return;
		}

		// ---- 通常のループ発生 ----
		// δタイムを加算
		emitterData_->frequencyTime += kFixedDeltaTime;

		// 射出間隔を上回ったら射出許可を出して時間を調整
		if (emitterData_->frequency <= emitterData_->frequencyTime) {
			emitterData_->frequencyTime -= emitterData_->frequency;
			emitterData_->emit = 1;
		} else {
			// 射出間隔を上回っていないので、射出許可は出せない
			emitterData_->emit = 0;
		}
	}

	void GPUParticle::EmitParticleOnGPU() {
		auto* commandList = DirectXCommon::GetInstance()->GetCommandList();

		commandList->SetComputeRootSignature(
			ComputePipeline::GetInstance()->GetRootSignature(ComputePipelineType::kEmitParticle)
		);
		commandList->SetPipelineState(
			ComputePipeline::GetInstance()->GetPipelineState(ComputePipelineType::kEmitParticle)
		);

		commandList->SetComputeRootConstantBufferView(0, emitterResource_->GetGPUVirtualAddress()); // b0
		commandList->SetComputeRootConstantBufferView(1, perFrameResource_->GetGPUVirtualAddress()); // b1
		commandList->SetComputeRootDescriptorTable(2, particleUavHandleGPU_);      // u0
		commandList->SetComputeRootDescriptorTable(3, freeListIndexUavHandleGPU_); // u1
		commandList->SetComputeRootDescriptorTable(4, freeListUavHandleGPU_);      // u2
		commandList->SetComputeRoot32BitConstant(5, maxParticleCount_, 0);         // b2

		// Emitterは1つなのでDispatchは(1,1,1)でよい
		commandList->Dispatch(1, 1, 1);
	}

	void GPUParticle::UpdateParticleOnGPU() {
		auto* commandList = DirectXCommon::GetInstance()->GetCommandList();

		commandList->SetComputeRootSignature(
			ComputePipeline::GetInstance()->GetRootSignature(ComputePipelineType::kUpdateParticle)
		);
		commandList->SetPipelineState(
			ComputePipeline::GetInstance()->GetPipelineState(ComputePipelineType::kUpdateParticle)
		);

		commandList->SetComputeRootConstantBufferView(0, perFrameResource_->GetGPUVirtualAddress()); // b1
		commandList->SetComputeRootDescriptorTable(1, particleUavHandleGPU_);      // u0
		commandList->SetComputeRootDescriptorTable(2, freeListIndexUavHandleGPU_); // u1
		commandList->SetComputeRootDescriptorTable(3, freeListUavHandleGPU_);      // u2
		commandList->SetComputeRoot32BitConstant(4, maxParticleCount_, 0);         // b2
		commandList->SetComputeRootConstantBufferView(5, lifeCurveResource_->GetGPUVirtualAddress()); // b3

		// numthreads(1024, 1, 1)なので、1024を超えるmaxParticleCount_にも対応できるよう
		// グループ数を切り上げで計算する
		uint32_t groupCount = (maxParticleCount_ + 1023) / 1024;
		commandList->Dispatch(groupCount, 1, 1);
	}

	void GPUParticle::DispatchParticleComputeShaders() {
		auto* dxCommon = DirectXCommon::GetInstance();
		auto* commandList = dxCommon->GetCommandList();

		// Update()はPreDraw()より前に呼ばれる可能性があるため、念のため
		// ディスクリプタヒープを明示的にセットしておく（何度呼んでも問題ない）。
		ID3D12DescriptorHeap* descriptorHeaps[] = { dxCommon->GetSrvHeap() };
		commandList->SetDescriptorHeaps(_countof(descriptorHeaps), descriptorHeaps);

		// Draw()の最後にNON_PIXEL_SHADER_RESOURCE状態にしているので、
		// EmitParticle→UpdateParticleの両方を実行する間だけUNORDERED_ACCESSに戻す。
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = particleResource_.Get();
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
		commandList->ResourceBarrier(1, &barrier);

		EmitParticleOnGPU();

		// EmitParticleでのgParticles/gFreeListIndex/gFreeListへの書き込みが終わってから
		// UpdateParticleが読み書きするように、依存関係をUAVバリアで明示する。
		// 同じ状態(UNORDERED_ACCESS)のままなのでTransitionでは対応できない。
		D3D12_RESOURCE_BARRIER uavBarriers[3] = {};
		uavBarriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
		uavBarriers[0].UAV.pResource = particleResource_.Get();
		uavBarriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
		uavBarriers[1].UAV.pResource = freeListIndexResource_.Get();
		uavBarriers[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
		uavBarriers[2].UAV.pResource = freeListResource_.Get();
		commandList->ResourceBarrier(3, uavBarriers);

		UpdateParticleOnGPU();

		// UpdateParticleの書き込み完了を保証してから読み取り状態に戻す
		commandList->ResourceBarrier(3, uavBarriers);

		// UNORDERED_ACCESS -> NON_PIXEL_SHADER_RESOURCE（Draw()でVSからSRVとして読むため）
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		commandList->ResourceBarrier(1, &barrier);
	}

	void GPUParticle::Update() {
		if (perFrameData_ != nullptr) {
			perFrameData_->time += kFixedDeltaTime;
			perFrameData_->deltaTime = kFixedDeltaTime;
		}

		UpdateEmitterData();
		if (emitterData_ != nullptr && emitterData_->emit != 0 && perFrameData_ != nullptr) {
			perFrameData_->emitCount += 1;
		}
		DispatchParticleComputeShaders();
	}

	void GPUParticle::Draw(const Camera& camera) {
		UpdatePerViewData(camera);

		auto* commandList = DirectXCommon::GetInstance()->GetCommandList();

		commandList->SetGraphicsRootSignature(
			GraphicsPipeline::GetInstance()->GetRootSignature(PipelineType::kGPUParticle)
		);
		commandList->SetPipelineState(
			GraphicsPipeline::GetInstance()->GetPipelineState(PipelineType::kGPUParticle, blendMode_)
		);

		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		// インデックスバッファは使わない

		commandList->SetGraphicsRootConstantBufferView(0, materialResource_->GetGPUVirtualAddress());
		commandList->SetGraphicsRootDescriptorTable(1, particleSrvHandleGPU_);

		D3D12_GPU_DESCRIPTOR_HANDLE textureHandle = TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle_);
		commandList->SetGraphicsRootDescriptorTable(2, textureHandle);

		commandList->SetGraphicsRootConstantBufferView(3, perViewResource_->GetGPUVirtualAddress());

		// 更新はまだ行っていないので、Resource内に存在する分すべて（maxParticleCount_個）を描画する。
		// Scaleが0（未初期化）であれば何も見えないのが正しい。
		commandList->DrawInstanced(vertexCount_, maxParticleCount_, 0, 0);
	}
}