#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include <d3d12.h>
#include <wrl.h>

namespace EwanEngine {

	/// <summary>
	/// 毎フレーム変わる小さなデータ（定数バッファ）を置く、フレームごとの転送用の置き場所（参考記事の「一時用のリングバッファ」）。
	/// </summary>
	/// <remarks>
	/// フレームごとに大きな upload ヒープを持ち、頭から順に詰めて番地を返します。そのフレームの GPU の仕事が終わったと
	/// 分かったら（`BeginFrame` で同じ枠に戻ってきたら）頭から使い直します。
	///
	/// - 物ごとに専用の定数バッファ（1つにつき 64KB 単位で確保される）を持たなくてよくなる
	/// - GPU が前のフレームの値を読んでいる最中に、CPU が次のフレームの値で上書きしない（フレームで場所が別）
	///
	/// 足りなくなったらそのフレームの分だけ塊を足します（減らさない）。
	/// </remarks>
	class FrameUploadRing {
	public:
		struct Allocation {
			void* cpu = nullptr;
			D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
		};

		void Initialize(ID3D12Device* device, uint32_t frameCount, size_t chunkSize);
		void Finalize();

		/// <summary>この枠を使い始める。**その枠を前に使ったフレームの GPU の仕事が終わってから**呼ぶこと</summary>
		void BeginFrame(uint32_t frameIndex);

		/// <summary>今の枠から切り出す。定数バッファにそのまま使えるよう 256 バイト境界にそろえる</summary>
		Allocation Allocate(size_t size, size_t alignment = 256);

		/// <summary>今の枠で使った量（ImGui の表示用）</summary>
		size_t GetUsedBytes() const;

	private:
		struct Chunk {
			Microsoft::WRL::ComPtr<ID3D12Resource> resource;
			uint8_t* cpu = nullptr;
			D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
			size_t size = 0;
		};
		struct Frame {
			std::vector<Chunk> chunks;
			size_t chunk = 0;
			size_t offset = 0;
		};

		Chunk CreateChunk(size_t size);

		ID3D12Device* device_ = nullptr;
		std::vector<Frame> frames_;
		uint32_t current_ = 0;
		size_t chunkSize_ = 0;
	};
}
