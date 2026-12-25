#include "GPUParticle.h"

#include <array>
#include <cassert>

#include "base/GraphicsDevice.h"
#include "Base/FrameTimer.h"
#include "Graphics/TextureManager.h"
#include "Graphics/ComputePipeline.h"

using namespace MyMath;

namespace EwanEngine {

	//=============================================================================
	// 作る・壊す・やり直す
	//=============================================================================


	// ===== 壊す（SRV / UAV の枠を返す） =====
	GPUParticle::~GPUParticle() {
		// 返さないと、ゲームを作り直すたびに1024枠のヒープが一方通行で埋まります。
		// 0（未確保）は FreeSrvIndex が予約枠として無視します
		if (GraphicsDevice* graphicsDevice = GraphicsDevice::GetInstance()) {
			graphicsDevice->FreeSrvIndex(particleUavIndex_);
			graphicsDevice->FreeSrvIndex(particleSrvIndex_);
			graphicsDevice->FreeSrvIndex(freeListIndexUavIndex_);
			graphicsDevice->FreeSrvIndex(freeListUavIndex_);
		}
	}

	// ===== 作って初期化する =====
	std::unique_ptr<GPUParticle> GPUParticle::Create(uint32_t textureHandle, uint32_t maxParticleCount) {
		auto particle = std::make_unique<GPUParticle>();
		particle->Initialize(textureHandle, maxParticleCount);
		return particle;
	}

	// ===== GPU の入れ物を全部作る =====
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
		InitializeParticlesOnGPU();
	}

	// ===== 出ている粒を全部消す =====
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
		InitializeParticlesOnGPU();
	}

	//=============================================================================
	// GPU の入れ物を作る
	//=============================================================================


	// ===== 板ポリの頂点を作る =====
	void GPUParticle::CreateVertexResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		vertexResource_ = graphicsDevice->CreateBufferResource(sizeof(VertexData) * vertexCount_);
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

	// ===== 粒の本体のバッファを作る =====
	void GPUParticle::CreateParticleResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// DEFAULTヒープ + UAV許可フラグ。CPUから直接Mapはできない。
		// 今回は「描画パイプラインが通るか」の確認が目的なので、初期データの
		// アップロード（Upload->Copy）やCompute Shaderでの初期化はまだ行わない。
		// scaleが0（未初期化域はCOMMON状態のゼロクリアに依存）の場合は
		// 何も見えなくて正しい。
		particleResource_.Attach(graphicsDevice->CreateUAVBufferResource(sizeof(Particle) * maxParticleCount_), D3D12_RESOURCE_STATE_COMMON);
	}

	// ===== 粒を書く窓（UAV）を作る =====
	void GPUParticle::CreateParticleUAV() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		particleUavIndex_ = graphicsDevice->AllocateSrvIndex();
		graphicsDevice->CreateBufferUAV(
			particleResource_.Get(),
			particleUavIndex_,
			maxParticleCount_,
			sizeof(Particle)
		);

		particleUavHandleGPU_ = graphicsDevice->GetSrvGPUHandle(particleUavIndex_);
	}

	// ===== 粒を読む窓（SRV）を作る =====
	void GPUParticle::CreateParticleSRV() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		particleSrvIndex_ = graphicsDevice->AllocateSrvIndex();
		graphicsDevice->CreateBufferSRV(
			particleResource_.Get(),
			particleSrvIndex_,
			maxParticleCount_,
			sizeof(Particle)
		);

		particleSrvHandleGPU_ = graphicsDevice->GetSrvGPUHandle(particleSrvIndex_);
	}

	// ===== カメラの値の初期値 =====
	void GPUParticle::CreatePerViewResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
		perViewData_ = perViewConstant_.Data();

		perViewData_->viewProjection = MakeIdentity4x4();
		perViewData_->billboardMatrix = MakeIdentity4x4();
	}

	// ===== 見た目の値の初期値 =====
	void GPUParticle::CreateMaterialResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
		materialData_ = materialConstant_.Data();

		materialData_->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData_->uvTransform = MakeIdentity4x4();
	}

	// ===== 発生源の値の初期値 =====
	void GPUParticle::CreateEmitterResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// CBufferとして送るのでUploadHeapに作成する
		// 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
		emitterData_ = emitterConstant_.Data();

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

	// ===== フレームごとの値の初期値 =====
	void GPUParticle::CreatePerFrameResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();
		// 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
		perFrameData_ = perFrameConstant_.Data();

		perFrameData_->time = 0.0f;
		perFrameData_->deltaTime = kFixedDeltaTime;
		perFrameData_->emitCount = 0;
	}

	// ===== 寿命に沿った変化の初期値 =====
	void GPUParticle::CreateLifeCurveResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();
		// 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
		lifeCurveData_ = lifeCurveConstant_.Data();

		// Mapしたポインタへの書き込みではコンストラクタが走らないので、
		// 「何も起きない」値を明示的に入れておく（EmitterSphereと同じ理由）
		lifeCurveData_->endColor = { 1.0f, 1.0f, 1.0f };
		lifeCurveData_->colorRate = 0.0f;
		lifeCurveData_->scalePerFrame = 1.0f;
		lifeCurveData_->padding[0] = 0.0f;
		lifeCurveData_->padding[1] = 0.0f;
		lifeCurveData_->padding[2] = 0.0f;
	}

	// ===== 空き番号のスタックを作る =====
	void GPUParticle::CreateFreeListResources() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// gFreeListIndex: int32_t 1個。FreeList(スタック)の現在位置
		freeListIndexResource_.Attach(graphicsDevice->CreateUAVBufferResource(sizeof(int32_t)), D3D12_RESOURCE_STATE_COMMON);
		freeListIndexUavIndex_ = graphicsDevice->AllocateSrvIndex();
		graphicsDevice->CreateBufferUAV(
			freeListIndexResource_.Get(),
			freeListIndexUavIndex_,
			1,
			sizeof(int32_t)
		);
		freeListIndexUavHandleGPU_ = graphicsDevice->GetSrvGPUHandle(freeListIndexUavIndex_);

		// gFreeList: uint32_t × maxParticleCount_。死んでいるParticleのIndexを積むスタック本体
		freeListResource_.Attach(graphicsDevice->CreateUAVBufferResource(sizeof(uint32_t) * maxParticleCount_), D3D12_RESOURCE_STATE_COMMON);
		freeListUavIndex_ = graphicsDevice->AllocateSrvIndex();
		graphicsDevice->CreateBufferUAV(
			freeListResource_.Get(),
			freeListUavIndex_,
			maxParticleCount_,
			sizeof(uint32_t)
		);
		freeListUavHandleGPU_ = graphicsDevice->GetSrvGPUHandle(freeListUavIndex_);
	}

	// ===== 粒と空き番号を GPU で初期状態にする =====
	void GPUParticle::InitializeParticlesOnGPU() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();
		auto* commandList = graphicsDevice->GetCommandList();

		// --- 書き込める状態にする ---
		// 3つとも書き込み先（UAV）へ。初回か Clear() からの撃ち直しかで前の状態が違うが、GpuResource が覚えている
		// （もう UAV のものは何も出さない）
		BarrierBatch toUav;
		toUav.Transition(particleResource_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		toUav.Transition(freeListIndexResource_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		toUav.Transition(freeListResource_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		toUav.Flush(commandList);

		// --- 初期化のシェーダを撃つ ---
		commandList->SetComputeRootSignature(
			ComputePipeline::GetInstance()->GetRootSignature(ComputePipelineType::kGPUParticleInit)
		);
		commandList->SetPipelineState(
			ComputePipeline::GetInstance()->GetPipelineState(ComputePipelineType::kGPUParticleInit)
		);

		// PreDraw()より前（メインループ開始前）に呼ばれるため、まだ
		// ディスクリプタヒープがコマンドリストにセットされていない。
		// SetComputeRootDescriptorTableの前に明示的にセットしておく。
		std::array<ID3D12DescriptorHeap*, 1> descriptorHeaps = { graphicsDevice->GetSrvHeap() };
		commandList->SetDescriptorHeaps(static_cast<UINT>(descriptorHeaps.size()), descriptorHeaps.data());

		commandList->SetComputeRootDescriptorTable(0, particleUavHandleGPU_);      // u0
		commandList->SetComputeRootDescriptorTable(1, freeListIndexUavHandleGPU_); // u1
		commandList->SetComputeRootDescriptorTable(2, freeListUavHandleGPU_);      // u2
		commandList->SetComputeRoot32BitConstant(3, maxParticleCount_, 0);         // b2

		// numthreads(1024, 1, 1)なので、1024を超えるmaxParticleCount_にも対応できるよう
		// グループ数を切り上げで計算する
		uint32_t groupCount = (maxParticleCount_ + 1023) / 1024;
		commandList->Dispatch(groupCount, 1, 1);

		// --- 描画で読める状態に戻す ---
		// UAV書き込み完了を保証してから、gParticles だけ VS から SRV として読む状態へ。
		// gFreeListIndex/gFreeList は今後も Compute Shader からしか使わないので UAV のまま
		BarrierBatch toRead;
		toRead.Uav(particleResource_);
		toRead.Transition(particleResource_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		toRead.Flush(commandList);
	}

	//=============================================================================
	// 更新
	//=============================================================================


	// ===== カメラの行列とビルボードの向きを写す =====
	void GPUParticle::UpdatePerViewData(const Camera& camera) {
		if (perViewData_ == nullptr) {
			return;
		}

		perViewData_->viewProjection = Multiply(camera.matView, camera.matProjection);

		// Particle2D::MakeWVPのビルボード抽出と同じロジック
		// (View行列の回転成分だけを取り出したもの)
		// View の回転は「カメラの向きの逆」なので、転置（行と列の入れ替え）するとカメラの向きそのものになり、板がいつもカメラを向く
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

	// ===== このフレームに出すかを決める =====
	void GPUParticle::UpdateEmitterData() {
		if (emitterData_ == nullptr) {
			return;
		}

		// --- 単発バースト（Emit()呼び出し） ---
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

		// --- Active/非Activeの切り替え ---
		// falseの間はfrequencyTimeの蓄積も止め、再度Activeになったときに
		// 溜まっていた分でいきなり大量発生しないようにする。
		if (!isActive_) {
			emitterData_->emit = 0;
			return;
		}

		// --- 通常のループ発生 ---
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

	// ===== 粒を出すシェーダを撃つ =====
	void GPUParticle::EmitParticleOnGPU() {
		auto* commandList = GraphicsDevice::GetInstance()->GetCommandList();

		commandList->SetComputeRootSignature(
			ComputePipeline::GetInstance()->GetRootSignature(ComputePipelineType::kEmitParticle)
		);
		commandList->SetPipelineState(
			ComputePipeline::GetInstance()->GetPipelineState(ComputePipelineType::kEmitParticle)
		);

		commandList->SetComputeRootConstantBufferView(0, emitterConstant_.GpuAddress()); // b0
		commandList->SetComputeRootConstantBufferView(1, perFrameConstant_.GpuAddress()); // b1
		commandList->SetComputeRootDescriptorTable(2, particleUavHandleGPU_);      // u0
		commandList->SetComputeRootDescriptorTable(3, freeListIndexUavHandleGPU_); // u1
		commandList->SetComputeRootDescriptorTable(4, freeListUavHandleGPU_);      // u2
		commandList->SetComputeRoot32BitConstant(5, maxParticleCount_, 0);         // b2

		// Emitterは1つなのでDispatchは(1,1,1)でよい
		commandList->Dispatch(1, 1, 1);
	}

	// ===== 粒を動かすシェーダを撃つ =====
	void GPUParticle::UpdateParticleOnGPU() {
		auto* commandList = GraphicsDevice::GetInstance()->GetCommandList();

		commandList->SetComputeRootSignature(
			ComputePipeline::GetInstance()->GetRootSignature(ComputePipelineType::kUpdateParticle)
		);
		commandList->SetPipelineState(
			ComputePipeline::GetInstance()->GetPipelineState(ComputePipelineType::kUpdateParticle)
		);

		commandList->SetComputeRootConstantBufferView(0, perFrameConstant_.GpuAddress()); // b1
		commandList->SetComputeRootDescriptorTable(1, particleUavHandleGPU_);      // u0
		commandList->SetComputeRootDescriptorTable(2, freeListIndexUavHandleGPU_); // u1
		commandList->SetComputeRootDescriptorTable(3, freeListUavHandleGPU_);      // u2
		commandList->SetComputeRoot32BitConstant(4, maxParticleCount_, 0);         // b2
		commandList->SetComputeRootConstantBufferView(5, lifeCurveConstant_.GpuAddress()); // b3

		// numthreads(1024, 1, 1)なので、1024を超えるmaxParticleCount_にも対応できるよう
		// グループ数を切り上げで計算する
		uint32_t groupCount = (maxParticleCount_ + 1023) / 1024;
		commandList->Dispatch(groupCount, 1, 1);
	}

	// ===== 出す → 動かすを続けて撃つ =====
	void GPUParticle::DispatchParticleComputeShaders() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();
		auto* commandList = graphicsDevice->GetCommandList();

		// --- 書き込める状態にする ---
		// Update()はPreDraw()より前に呼ばれる可能性があるため、念のため
		// ディスクリプタヒープを明示的にセットしておく（何度呼んでも問題ない）。
		std::array<ID3D12DescriptorHeap*, 1> descriptorHeaps = { graphicsDevice->GetSrvHeap() };
		commandList->SetDescriptorHeaps(static_cast<UINT>(descriptorHeaps.size()), descriptorHeaps.data());

		// EmitParticle→UpdateParticle の両方を実行する間だけ UAV にする
		TransitionNow(commandList, particleResource_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

		// --- 出す ---
		EmitParticleOnGPU();

		// --- 動かす（出し終わるのを待ってから） ---
		// EmitParticleでのgParticles/gFreeListIndex/gFreeListへの書き込みが終わってから
		// UpdateParticleが読み書きするように、依存関係をUAVバリアで明示する。
		// 同じ状態(UNORDERED_ACCESS)のままなのでTransitionでは対応できない。
		BarrierBatch between;
		between.Uav(particleResource_);
		between.Uav(freeListIndexResource_);
		between.Uav(freeListResource_);
		between.Flush(commandList);

		UpdateParticleOnGPU();

		// --- 描画で読める状態に戻す ---
		// UpdateParticle の書き込み完了を保証してから、Draw() で VS が SRV として読む状態へ
		BarrierBatch after;
		after.Uav(particleResource_);
		after.Uav(freeListIndexResource_);
		after.Uav(freeListResource_);
		after.Transition(particleResource_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		after.Flush(commandList);
	}

	// ===== 1刻み進める =====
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

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 粒を全部描く =====
	void GPUParticle::Draw(const Camera& camera) {
		UpdatePerViewData(camera);

		auto* commandList = GraphicsDevice::GetInstance()->GetCommandList();

		commandList->SetGraphicsRootSignature(
			GraphicsPipeline::GetInstance()->GetRootSignature(PipelineType::kGPUParticle)
		);
		commandList->SetPipelineState(
			GraphicsPipeline::GetInstance()->GetPipelineState(PipelineType::kGPUParticle, blendMode_)
		);

		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		// インデックスバッファは使わない

		commandList->SetGraphicsRootConstantBufferView(0, materialConstant_.GpuAddress());
		commandList->SetGraphicsRootDescriptorTable(1, particleSrvHandleGPU_);

		D3D12_GPU_DESCRIPTOR_HANDLE textureHandle = TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle_);
		commandList->SetGraphicsRootDescriptorTable(2, textureHandle);

		commandList->SetGraphicsRootConstantBufferView(3, perViewConstant_.GpuAddress());

		// 更新はまだ行っていないので、Resource内に存在する分すべて（maxParticleCount_個）を描画する。
		// Scaleが0（未初期化）であれば何も見えないのが正しい。
		commandList->DrawInstanced(vertexCount_, maxParticleCount_, 0, 0);
	}
}