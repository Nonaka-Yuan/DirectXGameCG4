#pragma once
#include <cstring>

#include "Base/GraphicsDevice.h"

namespace EwanEngine {

	/// <summary>
	/// 定数バッファ1つぶん。**値は CPU 側に持ち、GPU の番地を聞かれたときにそのフレームのリングへ写します。**
	/// </summary>
	/// <remarks>
	/// GPU が前のフレームの値を読んでいる最中に、次のフレームの値で上書きしないための仕組みです
	/// （フレームごとに置き場所が別になる）。物ごとに専用の定数バッファを確保しないので、数が増えても軽い。
	///
	/// - 1フレームに1回は必ず写す（値を変えていなくても。前のフレームの置き場所はもう使えないため）
	/// - `Value()`（書ける方）や `MarkDirty()` の後は、同じフレームでも写し直す
	/// - ポインタ（`Data()`）を持ち続けて書く使い方は、そのフレームで最初に番地を聞かれた時点の値が使われる
	/// </remarks>
	template <class T>
	class FrameConstant {
	public:
		T& Value() { dirty_ = true; return value_; }
		const T& Value() const { return value_; }
		/// <summary>持ち続けて書いてよいポインタ（ライトの data など、前からある書き方のため）</summary>
		T* Data() { return &value_; }

		void MarkDirty() { dirty_ = true; }

		D3D12_GPU_VIRTUAL_ADDRESS GpuAddress() const {
			GraphicsDevice* dx = GraphicsDevice::GetInstance();
			const uint64_t frame = dx->GetFrameNumber();
			if (dirty_ || uploadedFrame_ != frame || address_ == 0) {
				const auto allocation = dx->AllocateUpload(sizeof(T));
				std::memcpy(allocation.cpu, &value_, sizeof(T));
				address_ = allocation.gpu;
				uploadedFrame_ = frame;
				dirty_ = false;
			}
			return address_;
		}

	private:
		T value_{};
		mutable uint64_t uploadedFrame_ = 0;
		mutable D3D12_GPU_VIRTUAL_ADDRESS address_ = 0;
		mutable bool dirty_ = true;
	};
}
