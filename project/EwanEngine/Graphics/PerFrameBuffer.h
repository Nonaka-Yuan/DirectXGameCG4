#pragma once
#include <array>
#include <cstdint>

#include "Base/GraphicsDevice.h"

namespace EwanEngine {

	/// <summary>
	/// 毎フレーム**中身を全部書き直す**バッファ（頂点・インスタンスの配列など）を、フレームの数だけ持つもの。
	/// </summary>
	/// <remarks>
	/// GPU は最大 kFramesInFlight フレーム遅れて読むので、1つのバッファを毎フレーム書き直すと、
	/// GPU が前のフレームの分を読んでいる最中に上書きしてしまう。フレームごとに別の複製へ書けば起きない。
	///
	/// **使い方:** 書く直前に `Current()` で今のフレームの複製を取り、そのフレームで使う分を全部書く。
	/// 前のフレームに書いた中身は残っていない（別の複製なので）。1回書いたら変わらない物には使わない（普通のバッファでよい）。
	/// 1つの定数なら `FrameConstant` の方が軽い。
	/// </remarks>
	class PerFrameBuffer {
	public:
		// --- 作る・手放す ---
		PerFrameBuffer() = default;
		PerFrameBuffer(const PerFrameBuffer&) = delete;
		PerFrameBuffer& operator=(const PerFrameBuffer&) = delete;
		~PerFrameBuffer() { Release(); }

		/// <summary>bytes の upload バッファをフレームの数だけ作って開く</summary>
		void Create(size_t bytes);
		/// <summary>シェーダから StructuredBuffer として読むための SRV を、複製ごとに作る</summary>
		void CreateStructuredSrv(uint32_t elementCount, uint32_t stride);
		/// <summary>GPU が使い終わってから手放す（ReleaseAfterGpu / FreeSrvIndex に渡す）</summary>
		void Release();

		// --- 今のフレームの複製を引く ---
		bool IsCreated() const { return copies_[0].resource != nullptr; }
		size_t GetSize() const { return size_; }

		/// <summary>今のフレームの複製（CPU から書く先）</summary>
		void* Current() const { return copies_[Index()].cpu; }
		template <class T>
		T* As() const { return static_cast<T*>(Current()); }

		D3D12_GPU_VIRTUAL_ADDRESS GpuAddress() const { return copies_[Index()].gpu; }
		D3D12_GPU_DESCRIPTOR_HANDLE SrvGpu() const { return copies_[Index()].srvGpu; }

	private:
		// --- 複製 ---
		static uint32_t Index() { return GraphicsDevice::GetInstance()->GetFrameIndex(); }

		struct Copy {
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			uint8_t* cpu = nullptr;
			D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
			uint32_t srvIndex = UINT32_MAX;
			D3D12_GPU_DESCRIPTOR_HANDLE srvGpu{};
		};
		std::array<Copy, GraphicsDevice::kFramesInFlight> copies_{};
		size_t size_ = 0;
	};
}
