#pragma once
#include <cassert>
#include <vector>

#include <d3d12.h>
#include <wrl.h>

namespace EwanEngine {

	//=============================================================================
	// リソースと今の状態
	//=============================================================================


	/// <summary>
	/// GPU のリソースと「今どの状態か」のひと組（参考記事の ResourceStateTracker の役目を、リソース側に持たせた形）。
	/// </summary>
	/// <remarks>
	/// 状態をリソースと一緒に持つので、番地の表から消し忘れて別のリソースと取り違える、ということが起きません。
	/// **状態は `BarrierBatch` を通して変えてください。** 直接 `ResourceBarrier` を出すと、ここの記録と実際がずれます。
	/// </remarks>
	struct GpuResource {
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;

		/// <summary>作った（受け取った）リソースと、そのときの状態を覚えます</summary>
		void Attach(Microsoft::WRL::ComPtr<ID3D12Resource> r, D3D12_RESOURCE_STATES initial) {
			resource = std::move(r);
			state = initial;
		}
		void Reset() {
			resource.Reset();
			state = D3D12_RESOURCE_STATE_COMMON;
		}
		ID3D12Resource* Get() const { return resource.Get(); }
		explicit operator bool() const { return resource != nullptr; }
	};

	//=============================================================================
	// バリアをためて出す
	//=============================================================================


	/// <summary>
	/// バリアをためて1回で出すもの。**遷移したい先だけ言えば、前の状態は自動で埋まり、同じ状態なら何も出しません。**
	/// </summary>
	/// <remarks>
	/// <code>
	/// BarrierBatch barriers;
	/// barriers.Transition(offscreen, D3D12_RESOURCE_STATE_RENDER_TARGET);
	/// barriers.Transition(depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	/// barriers.Flush(commandList);   // ここで1回の ResourceBarrier にまとめて出る
	/// </code>
	/// Flush を忘れると記録だけ進んで実際は遷移していないので、壊れたときに assert で止めます。
	/// </remarks>
	class BarrierBatch {
	public:
		BarrierBatch() = default;
		BarrierBatch(const BarrierBatch&) = delete;
		BarrierBatch& operator=(const BarrierBatch&) = delete;
		~BarrierBatch() { assert(pending_.empty() && "BarrierBatch: Flush を呼ばずに捨てました"); }

		void Transition(GpuResource& target, D3D12_RESOURCE_STATES after) {
			if (!target.resource || target.state == after) { return; }
			D3D12_RESOURCE_BARRIER barrier{};
			barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
			barrier.Transition.pResource = target.Get();
			barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
			barrier.Transition.StateBefore = target.state;
			barrier.Transition.StateAfter = after;
			pending_.push_back(barrier);
			target.state = after;
		}

		/// <summary>UAV の書き込みを、次の読み書きより前に終わらせる（状態は変わらない）</summary>
		void Uav(GpuResource& target) {
			D3D12_RESOURCE_BARRIER barrier{};
			barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
			barrier.UAV.pResource = target.Get();
			pending_.push_back(barrier);
		}

		/// <summary>すべての UAV の書き込みを、次の読み書きより前に終わらせる（レイトレの木を作る順番を守るのに使う）</summary>
		void UavAll() {
			D3D12_RESOURCE_BARRIER barrier{};
			barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
			barrier.UAV.pResource = nullptr;
			pending_.push_back(barrier);
		}

		void Flush(ID3D12GraphicsCommandList* commandList) {
			if (pending_.empty()) { return; }
			commandList->ResourceBarrier(static_cast<UINT>(pending_.size()), pending_.data());
			pending_.clear();
		}

	private:
		std::vector<D3D12_RESOURCE_BARRIER> pending_;
	};

	//=============================================================================
	// 近道
	//=============================================================================


	/// <summary>1つだけ遷移してすぐ出す近道</summary>
	inline void TransitionNow(ID3D12GraphicsCommandList* commandList, GpuResource& target, D3D12_RESOURCE_STATES after) {
		BarrierBatch barriers;
		barriers.Transition(target, after);
		barriers.Flush(commandList);
	}
}
