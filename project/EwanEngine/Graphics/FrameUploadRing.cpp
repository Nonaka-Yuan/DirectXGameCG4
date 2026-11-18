#include "FrameUploadRing.h"

#include <algorithm>
#include <cassert>

#include "Base/GpuCheck.h"

namespace EwanEngine {

	//=============================================================================
	// 初期化・終了
	//=============================================================================


	// ===== フレームの数だけ置き場を作る =====
	void FrameUploadRing::Initialize(ID3D12Device* device, uint32_t frameCount, size_t chunkSize) {
		device_ = device;
		chunkSize_ = chunkSize;
		frames_.assign(frameCount, Frame{});
		for (Frame& frame : frames_) {
			frame.chunks.push_back(CreateChunk(chunkSize_));
		}
		current_ = 0;
	}

	// ===== 置き場を全部手放す =====
	void FrameUploadRing::Finalize() {
		frames_.clear();
		device_ = nullptr;
	}

	// ===== upload ヒープの塊を1つ作る =====
	FrameUploadRing::Chunk FrameUploadRing::CreateChunk(size_t size) {
		D3D12_HEAP_PROPERTIES heap{};
		heap.Type = D3D12_HEAP_TYPE_UPLOAD;
		D3D12_RESOURCE_DESC desc{};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = size;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

		Chunk chunk;
		chunk.size = size;
		EW_CHECK_HR(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&chunk.resource)));
		// upload ヒープは開きっぱなしでよい（閉じる必要がない）
		EW_CHECK_HR(chunk.resource->Map(0, nullptr, reinterpret_cast<void**>(&chunk.cpu)));
		chunk.gpu = chunk.resource->GetGPUVirtualAddress();
		return chunk;
	}

	//=============================================================================
	// 切り出す
	//=============================================================================


	// ===== この枠を頭から使い直す =====
	void FrameUploadRing::BeginFrame(uint32_t frameIndex) {
		assert(frameIndex < frames_.size());
		current_ = frameIndex;
		frames_[current_].chunk = 0;
		frames_[current_].offset = 0;
	}

	// ===== 今の枠から切り出す =====
	FrameUploadRing::Allocation FrameUploadRing::Allocate(size_t size, size_t alignment) {
		Frame& frame = frames_[current_];
		// alignment の倍数へ切り上げる（alignment は 2 のべき乗なので、足してから下のビットを落とせばよい）
		size_t offset = (frame.offset + alignment - 1) & ~(alignment - 1);
		// 今の塊に入らなければ次の塊へ。無ければ足す（足した塊はこの枠でずっと使い回す）
		while (offset + size > frame.chunks[frame.chunk].size) {
			++frame.chunk;
			if (frame.chunk == frame.chunks.size()) {
				frame.chunks.push_back(CreateChunk((std::max)(chunkSize_, size)));
			}
			offset = 0;
		}
		frame.offset = offset + size;
		const Chunk& chunk = frame.chunks[frame.chunk];
		return { chunk.cpu + offset, chunk.gpu + offset };
	}

	// ===== 今の枠で使った量 =====
	size_t FrameUploadRing::GetUsedBytes() const {
		if (frames_.empty()) { return 0; }
		const Frame& frame = frames_[current_];
		size_t used = frame.offset;
		for (size_t i = 0; i < frame.chunk; ++i) { used += frame.chunks[i].size; }
		return used;
	}
}
