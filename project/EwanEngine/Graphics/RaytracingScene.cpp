#include "RaytracingScene.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "3D/Model.h"
#include "Base/GraphicsDevice.h"
#include "Base/GpuCheck.h"
#include "Graphics/GpuResource.h"

namespace EwanEngine {

	static_assert(GraphicsDevice::kFramesInFlight == 2, "RaytracingScene はフレームの枠ごとに2つずつ持っている");

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>形が変わらない BLAS を、これだけの回使われなければ捨てる</summary>
		constexpr uint64_t kStaticBlasKeepBuilds = 120;

		// ===== モデルの形を DXR の三角形の説明にする =====
		D3D12_RAYTRACING_GEOMETRY_DESC MakeGeometry(const Model::RayGeometry& g) {
			D3D12_RAYTRACING_GEOMETRY_DESC geometry{};
			geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
			// 不透明として扱う（any hit を呼ばない。影は「何かに当たったか」だけ分かればよい）
			geometry.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
			geometry.Triangles.VertexBuffer.StartAddress = g.vertices;
			geometry.Triangles.VertexBuffer.StrideInBytes = g.vertexStride;
			geometry.Triangles.VertexCount = g.vertexCount;
			geometry.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT; // 頂点の先頭の float4 の xyz
			if (g.indexCount > 0) {
				geometry.Triangles.IndexBuffer = g.indices;
				geometry.Triangles.IndexCount = g.indexCount;
				geometry.Triangles.IndexFormat = g.indexFormat;
			}
			return geometry;
		}

		// ===== BLAS を作る材料をまとめる =====
		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS MakeBottomInputs(const D3D12_RAYTRACING_GEOMETRY_DESC& geometry, bool dynamic) {
			D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
			inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
			inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
			inputs.NumDescs = 1;
			inputs.pGeometryDescs = &geometry;
			// 1回だけ作る物は光線が速く通る木に、毎フレーム作る物は作るのが速い木に
			inputs.Flags = dynamic ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD
				: D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
			return inputs;
		}
	}

	//=============================================================================
	// 壊す・置き場を用意する
	//=============================================================================


	// ===== 壊す（木を GPU の後で捨てる） =====
	RaytracingScene::~RaytracingScene() {
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		for (auto& [key, blas] : staticBlas_) { dx->ReleaseAfterGpu(std::move(blas.result.resource)); }
		for (auto& [key, blas] : dynamicBlas_) {
			for (Buffer& b : blas.result) { dx->ReleaseAfterGpu(std::move(b.resource)); }
			for (Buffer& b : blas.scratch) { dx->ReleaseAfterGpu(std::move(b.resource)); }
		}
		for (Buffer& b : tlas_) { dx->ReleaseAfterGpu(std::move(b.resource)); }
		for (Buffer& b : tlasScratch_) { dx->ReleaseAfterGpu(std::move(b.resource)); }
	}

	// ===== 足りなければ置き場を作り直す =====
	void RaytracingScene::Ensure(Buffer& buffer, uint64_t size, bool accelerationStructure) {
		if (buffer.resource && buffer.size >= size) { return; }
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		dx->ReleaseAfterGpu(std::move(buffer.resource));
		// 何度も作り直さないよう、少し大きめに取る
		const uint64_t bytes = (std::max)(size + size / 2, uint64_t{ 256 });
		if (!accelerationStructure) {
			// 作業用の場所は UAV（作られたときは COMMON。使うときに UAV へ自動で上がる）
			buffer.resource = dx->CreateUAVBufferResource(static_cast<size_t>(bytes));
		} else {
			// 木そのものは、作るときから RAYTRACING_ACCELERATION_STRUCTURE の状態に置く決まり
			D3D12_HEAP_PROPERTIES heap{};
			heap.Type = D3D12_HEAP_TYPE_DEFAULT;
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
			desc.Width = bytes;
			desc.Height = 1;
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.SampleDesc.Count = 1;
			desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
			EW_CHECK_HR(dx->GetDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&buffer.resource)));
		}
		buffer.size = bytes;
	}

	//=============================================================================
	// 木を作る
	//=============================================================================


	// ===== BLAS と TLAS を作る命令を積む =====
	// instances は std::span（呼ぶ側の配列を写さずに「先頭と数」で借りる物）
	D3D12_GPU_VIRTUAL_ADDRESS RaytracingScene::Build(std::span<const Instance> instances) {
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		ID3D12Device5* device = dx->GetDevice5();
		if (!device || instances.empty()) { return 0; }
		Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList4> commandList;
		if (FAILED(dx->GetCommandList()->QueryInterface(IID_PPV_ARGS(&commandList)))) { return 0; }
		++buildCount_;
		const uint32_t frame = dx->GetFrameIndex();

		// --- BLAS: 形ごと。作り終わる前に TLAS を作らないよう、最後に UAV のバリアを1つ ---
		std::vector<D3D12_RAYTRACING_INSTANCE_DESC> descs;
		descs.reserve(instances.size());
		bool builtAny = false;
		for (const Instance& instance : instances) {
			Model::RayGeometry g;
			if (!instance.model || !instance.model->GetRayGeometry(g)) { continue; }
			const D3D12_RAYTRACING_GEOMETRY_DESC geometry = MakeGeometry(g);
			const auto inputs = MakeBottomInputs(geometry, g.dynamic);

			D3D12_GPU_VIRTUAL_ADDRESS blasAddress = 0;
			if (g.dynamic) {
				DynamicBlas& blas = dynamicBlas_[instance.model];
				blas.lastUsed = buildCount_;
				D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
				device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
				Ensure(blas.result[frame], info.ResultDataMaxSizeInBytes, true);
				Ensure(blas.scratch[frame], info.ScratchDataSizeInBytes, false);
				D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
				build.Inputs = inputs;
				build.DestAccelerationStructureData = blas.result[frame].resource->GetGPUVirtualAddress();
				build.ScratchAccelerationStructureData = blas.scratch[frame].resource->GetGPUVirtualAddress();
				commandList->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
				builtAny = true;
				blasAddress = build.DestAccelerationStructureData;
			} else {
				// try_emplace: 無ければ空の Blas を足して added = true、あれば何もせず added = false
				auto [it, added] = staticBlas_.try_emplace(g.vertexBuffer);
				Blas& blas = it->second;
				blas.lastUsed = buildCount_;
				if (added) {
					D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
					device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
					Ensure(blas.result, info.ResultDataMaxSizeInBytes, true);
					// 作業用の場所は1回きり。GPU が作り終わってから捨てる
					Buffer scratch;
					Ensure(scratch, info.ScratchDataSizeInBytes, false);
					D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
					build.Inputs = inputs;
					build.DestAccelerationStructureData = blas.result.resource->GetGPUVirtualAddress();
					build.ScratchAccelerationStructureData = scratch.resource->GetGPUVirtualAddress();
					commandList->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
					dx->ReleaseAfterGpu(std::move(scratch.resource));
					blas.vertexBuffer = g.vertexBuffer;
					blas.indexBuffer = g.indexBuffer;
					builtAny = true;
				}
				blasAddress = blas.result.resource->GetGPUVirtualAddress();
			}

			// エンジンの行列は行ベクトル（p × W、平行移動は4行目）。DXR は列ベクトルの 3x4 なので、転置して上の3行
			D3D12_RAYTRACING_INSTANCE_DESC desc{};
			const auto& m = instance.world->m;
			for (int r = 0; r < 3; ++r) {
				for (int c = 0; c < 4; ++c) { desc.Transform[r][c] = m[c][r]; }
			}
			desc.InstanceID = static_cast<UINT>(descs.size());
			desc.InstanceMask = 0xFF;
			// 拡大で裏返った物（負のスケール）もあるので、裏表を見ずに当てる
			desc.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE;
			desc.AccelerationStructure = blasAddress;
			descs.push_back(desc);
		}

		// --- 使われなくなった BLAS を捨てる ---
		// しばらく使われていない形の BLAS は捨てる（シーンから消えたモデル）
		for (auto it = staticBlas_.begin(); it != staticBlas_.end();) {
			if (buildCount_ - it->second.lastUsed < kStaticBlasKeepBuilds) { ++it; continue; }
			dx->ReleaseAfterGpu(std::move(it->second.result.resource));
			it = staticBlas_.erase(it);
		}
		// 動く BLAS はモデルごとなので、今回使われなかったら捨てる（そのモデルはもう無いかもしれない）
		for (auto it = dynamicBlas_.begin(); it != dynamicBlas_.end();) {
			if (it->second.lastUsed == buildCount_) { ++it; continue; }
			for (Buffer& b : it->second.result) { dx->ReleaseAfterGpu(std::move(b.resource)); }
			for (Buffer& b : it->second.scratch) { dx->ReleaseAfterGpu(std::move(b.resource)); }
			it = dynamicBlas_.erase(it);
		}
		if (descs.empty()) { return 0; }

		BarrierBatch barriers;
		if (builtAny) {
			barriers.UavAll();
			barriers.Flush(commandList.Get());
		}

		// --- TLAS: 並べ方はそのフレームのリングに書く（GPU が前のフレームのを読んでいる間に上書きしない） ---
		const size_t bytes = sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * descs.size();
		const auto upload = dx->AllocateUpload(bytes, D3D12_RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT);
		std::memcpy(upload.cpu, descs.data(), bytes);

		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
		inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
		inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
		inputs.NumDescs = static_cast<UINT>(descs.size());
		inputs.InstanceDescs = upload.gpu;
		inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
		D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
		device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
		Ensure(tlas_[frame], info.ResultDataMaxSizeInBytes, true);
		Ensure(tlasScratch_[frame], info.ScratchDataSizeInBytes, false);

		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
		build.Inputs = inputs;
		build.DestAccelerationStructureData = tlas_[frame].resource->GetGPUVirtualAddress();
		build.ScratchAccelerationStructureData = tlasScratch_[frame].resource->GetGPUVirtualAddress();
		commandList->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
		// 描く（ピクセルシェーダが光線を飛ばす）より前に作り終える
		barriers.UavAll();
		barriers.Flush(commandList.Get());
		return build.DestAccelerationStructureData;
	}
}
