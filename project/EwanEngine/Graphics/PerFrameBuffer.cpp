#include "PerFrameBuffer.h"

#include "Base/GpuCheck.h"

namespace EwanEngine {

	//=============================================================================
	// 作る・手放す
	//=============================================================================


	// ===== フレームの数だけ複製を作る =====
	void PerFrameBuffer::Create(size_t bytes) {
		Release();
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		size_ = bytes;
		for (Copy& copy : copies_) {
			copy.resource = dx->CreateBufferResource(bytes);
			// upload ヒープは開きっぱなしでよい
			EW_CHECK_HR(copy.resource->Map(0, nullptr, reinterpret_cast<void**>(&copy.cpu)));
			copy.gpu = copy.resource->GetGPUVirtualAddress();
		}
	}

	// ===== 複製ごとに StructuredBuffer の SRV を作る =====
	void PerFrameBuffer::CreateStructuredSrv(uint32_t elementCount, uint32_t stride) {
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		for (Copy& copy : copies_) {
			copy.srvIndex = dx->AllocateSrvIndex();
			dx->CreateBufferSRV(copy.resource.Get(), copy.srvIndex, elementCount, stride);
			copy.srvGpu = dx->GetSrvGPUHandle(copy.srvIndex);
		}
	}

	// ===== GPU が使い終わってから手放す =====
	void PerFrameBuffer::Release() {
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		for (Copy& copy : copies_) {
			if (copy.srvIndex != UINT32_MAX) {
				dx->FreeSrvIndex(copy.srvIndex);
				copy.srvIndex = UINT32_MAX;
			}
			if (copy.resource) {
				// GPU が前のフレームでまだ読んでいるかもしれない
				dx->ReleaseAfterGpu(std::move(copy.resource));
			}
			copy = Copy{};
		}
		size_ = 0;
	}
}
