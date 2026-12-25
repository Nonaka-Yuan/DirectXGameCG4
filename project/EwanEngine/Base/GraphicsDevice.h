#pragma once
#include <vector>
#include <cstdint>
#include <memory>
#include <string>
#include <array>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl.h>

#include "Graphics/FrameUploadRing.h"
#include "Graphics/GpuResource.h"
#include "Graphics/RenderFormats.h"

// リンクするライブラリ
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")

namespace EwanEngine {

	//=============================================================================
	// DirectX12 の土台（GraphicsDevice）
	//=============================================================================


	/// <summary>
	/// DirectX12 のデバイスと、それに結びついた物（コマンド・スワップチェーン・2フレーム同時の管理・SRV の枠）を持つ土台。
	/// </summary>
	/// <remarks>
	/// **「ゲームの絵をどう作るか」はここに書かない。** 描画先の絵は SceneRenderTargets、PNG への書き出しは TextureCapture。
	/// 絵の作り方を変えたときにここも変わるなら、置き場所が違う。
	/// </remarks>
	class GraphicsDevice {
	public:
		// --- 初期化・終了 ---
		/// <summary>
		/// GraphicsDevice の唯一のインスタンスを取得します（シングルトンパターン）。
		/// </summary>
		/// <returns>GraphicsDevice のインスタンスポインタ</returns>
		static GraphicsDevice* GetInstance();

		/// <summary>
		/// ソフトウェアの GPU（WARP）を使う。**初期化より前に呼ぶ**（起動の引数 -warp）。GPU の無い CI の機械で起動テスト・自動テストを流すため。
		/// </summary>
		/// <remarks>遅い（Sandbox で数十 fps）が、描く結果は同じ。呼ばなくても、ハードウェアの GPU が見つからなければ WARP にする</remarks>
		static void UseWarpAdapter(bool use) { useWarp_ = use; }
		/// <summary>D3D12 の GPU 側の検査を入れる（Debug だけ・とても重い。起動の引数 -gpuvalidation）。**初期化より前に呼ぶ**</summary>
		static void UseGpuValidation(bool use) { gpuValidation_ = use; }

		/// <summary>
		/// 各種DXGIデバイスの初期化、標準描画ターゲット、深度ステンシル、Fence、
		/// およびオフスクリーン用テクスチャ資源の割り当てを順に行います。
		/// </summary>
		/// <param name="width">初期描画画面の横幅解像度</param>
		/// <param name="height">初期描画画面の縦幅解像度</param>
		void Initialize(int32_t width, int32_t height);

		/// <summary>
		/// 同期用のフェンスイベントハンドルなどのOSリソースを安全に解放します。
		/// </summary>
		void Finalize();

		/// <summary>
		/// シングルトンインスタンスを破棄し、メモリを解放します。
		/// </summary>
		static void Destroy();

		// --- フレームの始まりと終わり ---
		/// <summary>
		/// 通常のバックバッファ描画を開始するための定型処理。
		/// リソースバリアの遷移、RTV/DSVのバインド、画面クリア、ビューポートの設定を行います。
		/// </summary>
		void PreDraw();

		/// <summary>
		/// 通常のバックバッファ描画を終了するための定型処理。
		/// リソースバリアをPresent状態に戻し、コマンドを実行、画面をフリップしてGPUの完了を待ちます。
		/// </summary>
		void PostDraw();

		/// <summary>
		/// 現在コマンドリストに積まれている未実行の描画命令を強制的にクローズ・実行し、
		/// GPUがその処理を完全に完了するまでCPUをブロックして同期します。
		/// </summary>
		void WaitForGPU();

		/// <summary>
		/// 同時に GPU に積んでおけるフレームの数。CPU は2フレーム先まで記録を進め、GPU はその間に前のフレームを描く。
		/// </summary>
		/// <remarks>
		/// **「更新の頭では GPU が止まっている」とは限りません。** 前のフレームはまだ描いている最中かもしれない。
		/// GPU が使っているかもしれない物は、すぐ捨てずに DeferDelete / ReleaseAfterGpu / FreeSrvIndex に渡してください。
		/// 毎フレーム変わる定数は FrameConstant（リングに写す）を使ってください。
		/// </remarks>
		static constexpr uint32_t kFramesInFlight = 2;

		/// <summary>今記録しているフレームの通し番号（1から増え続ける）。FrameConstant が「このフレームで写したか」を見るのに使う</summary>
		uint64_t GetFrameNumber() const { return frameNumber_; }

		/// <summary>今記録しているフレームの枠（0 .. kFramesInFlight-1）。フレームごとに複製を持つ物が、どれを書くか選ぶのに使う</summary>
		uint32_t GetFrameIndex() const { return frameIndex_; }

		/// <summary>今のフレームのリングから切り出す（定数バッファにそのまま使える 256 バイト境界）</summary>
		FrameUploadRing::Allocation AllocateUpload(size_t size, size_t alignment = 256) { return uploadRing_.Allocate(size, alignment); }

		/// <summary>前のフレームで使ったリングの量（リングは PostDraw の最後で空になるので、空にする直前の値）</summary>
		size_t GetUploadBytesLastFrame() const { return uploadBytesLastFrame_; }

		// --- GPU が使い終わってから捨てる ---
		/// <summary>
		/// GPU が使い終わるまで持っておいてから捨てます（モデル・描画の分身など、GPU の物を持つ物を消すとき）。
		/// 今のフレームの GPU の仕事が終わったと分かった時点で解放されます
		/// </summary>
		void DeferDelete(std::shared_ptr<void> object);
		template <class T>
		void DeferDelete(std::unique_ptr<T> object) {
			if (object) { DeferDelete(std::shared_ptr<void>(std::move(object))); }
		}

		// --- デバイスが落ちたとき ---
		/// <summary>
		/// デバイスが落ちたときの理由と DRED（GPU が最後にどの命令まで進んでいたか・どこのメモリで落ちたか）をログに書きます。
		/// EW_CHECK_HR から呼ばれます
		/// </summary>
		void ReportDeviceRemoved() const;

		// --- 画面の大きさ ---
		/// <summary>
		/// ウィンドウサイズ変更の通知を受け、GPUの同期、既存バッファの一時解放、
		/// スワップチェーンの再アロケーション、深度・オフスクリーン用テクスチャの再生成を安全に行います。
		/// </summary>
		/// <param name="width">新しい画面の横幅解像度</param>
		/// <param name="height">新しい画面の縦幅解像度</param>
		void ResizeBuffers(int32_t width, int32_t height);

		// --- SRV の枠 ---
		/// <summary>
		/// 共通のSRVデスクリプタヒープから、新しくテクスチャやバッファを登録するための空きインデックスを自動で1つ確保します。
		/// </summary>
		/// <returns>割り当てられた割り当てヒープインデックス</returns>
		/// <remarks>
		/// FreeSrvIndex で返却された枠があればそちらを再利用します。
		/// ヒープは kMaxSrvCount 枠しかないため、実行中に生成・破棄を繰り返すもの
		/// （敵機・弾など）は必ず破棄時に FreeSrvIndex を呼んでください。
		/// </remarks>
		uint32_t AllocateSrvIndex();

		/// <summary>
		/// AllocateSrvIndex で確保したSRVインデックスを返却します。
		/// </summary>
		/// <param name="index">返却するヒープインデックス</param>
		/// <remarks>
		/// 返却された枠がすぐ再利用されると、GPUがまだ読んでいるディスクリプタを
		/// 上書きしてしまいます。そのため実際に空き枠へ戻すのは次のフレーム以降です
		/// （その枠のフレームを GPU が終えた後に RecycleFrame が回収）。
		/// </remarks>
		void FreeSrvIndex(uint32_t index);

		/// <summary>
		/// このフレームのGPUの処理が終わるまで resource を持っておきます（終わったら手放します）。
		/// </summary>
		/// <remarks>
		/// 転送用の中間バッファのように、命令を積んだ後はもう要らないが、GPUが読み終わるまでは消せないものに使います。
		/// </remarks>
		void ReleaseAfterGpu(Microsoft::WRL::ComPtr<ID3D12Resource> resource);

		/// <summary>
		/// 今使われているSRV枠の数（予約枠を除く）。返却待ちのものは使用中に数えません。
		/// </summary>
		/// <remarks>**片付け漏れの確認用です。** ゲームを作り直しても、この数が元に戻れば漏れていません。</remarks>
		uint32_t GetSrvInUseCount() const {
			return nextSrvIndex_ - kReservedSrvCount
				- static_cast<uint32_t>(freeSrvIndices_.size())
				- static_cast<uint32_t>(PendingSrvCount());
		}

		// --- バッファとビューを作る ---
		/// <summary>
		/// 汎用的なStructuredBufferなどのリソースに対して、指定されたヒープインデックス位置にShaderResourceView(SRV)を生成します。
		/// </summary>
		/// <param name="resource">対象のGPUリソースポインタ</param>
		/// <param name="srvIndex">配置先となるSRVデスクリプタヒープのインデックス</param>
		/// <param name="numElements">バッファ内の要素総数</param>
		/// <param name="structureByteStride">1要素あたりのバイトサイズ</param>
		void CreateBufferSRV(
			ID3D12Resource* resource,
			uint32_t srvIndex,
			UINT numElements,
			UINT structureByteStride
		);

		/// <summary>
		/// CPUからのデータ書き込み（マッピング）に適した、UPLOADタイプの汎用的な定数・頂点・構造化バッファリソースを生成します。
		/// </summary>
		/// <param name="sizeInBytes">確保するバッファの全体バイトサイズ</param>
		/// <returns>生成されたリソースオブジェクトのComPtr</returns>
		Microsoft::WRL::ComPtr<ID3D12Resource> CreateBufferResource(size_t sizeInBytes);

		/// <summary>
		/// ComputeShaderなどから直接ランダムアクセス書き込みを行うための、DEFAULTタイプのUAV（Unordered Access View）許容バッファリソースを生成します。
		/// </summary>
		/// <param name="sizeInBytes">確保するバッファの全体バイトサイズ</param>
		/// <returns>生成されたUAV対応リソースオブジェクトのComPtr</returns>
		Microsoft::WRL::ComPtr<ID3D12Resource> CreateUAVBufferResource(size_t sizeInBytes);

		/// <summary>
		/// 生成されたUAV対応リソースに対して、指定されたヒープインデックス位置にUnorderedAccessView(UAV)を生成・割当します。
		/// </summary>
		/// <param name="resource">対象のUAV対応GPUリソースポインタ</param>
		/// <param name="uavIndex">配置先となるSRV/UAVデスクリプタヒープのインデックス</param>
		/// <param name="numElements">バッファ内の要素総数</param>
		/// <param name="structureByteStride">1要素あたりのバイトサイズ</param>
		void CreateBufferUAV(ID3D12Resource* resource, uint32_t uavIndex, UINT numElements, UINT structureByteStride);

		// --- 取得 ---
		// 各種Getter群
		Microsoft::WRL::ComPtr<ID3D12Device> GetDevice() const { return device_.Get(); }
		ID3D12GraphicsCommandList* GetCommandList() const { return commandList_.Get(); }

		/// <summary>レイトレ（DXR 1.1 の RayQuery）が使えるか。使えない GPU・WARP では false（影なしで描く）</summary>
		bool IsRaytracingSupported() const { return raytracingSupported_; }
		/// <summary>レイトレ用の形（BLAS / TLAS）を作るための版。使えないときは nullptr</summary>
		ID3D12Device5* GetDevice5() const { return raytracingSupported_ ? device5_.Get() : nullptr; }
		ID3D12GraphicsCommandList4* GetCommandList4() const;

		/// <summary>今描いている画面の絵（バックバッファ）。PreDraw と PostDraw の間に、画面を PNG に書くとき</summary>
		GpuResource& GetBackBuffer() { return backBuffers_[swapChain_->GetCurrentBackBufferIndex()]; }

		ID3D12DescriptorHeap* GetSrvHeap() const { return srvDescriptorHeap.Get(); }
		Microsoft::WRL::ComPtr<ID3D12CommandQueue> GetCommandQueue() const { return commandQueue_; }

		// ハンドル計算ヘルパー
		D3D12_CPU_DESCRIPTOR_HANDLE GetSrvCPUHandle(uint32_t index) const;
		D3D12_GPU_DESCRIPTOR_HANDLE GetSrvGPUHandle(uint32_t index) const;

		// --- 今の描画先の形式 ---
		/// <summary>
		/// 今の描画先の色の形式。PSO は描画先と形式が合っていないと描けないので、GraphicsPipeline がこれを見て
		/// 形式ごとの PSO を選ぶ（同じパイプラインを HDR の絵にも画面の絵にも描けるように）
		/// </summary>
		DXGI_FORMAT GetRenderTargetFormat() const { return renderTargetFormat_; }
		/// <summary>自分で描画先を設定したとき（ブルームの縮小した絵など）に、その形式を知らせる</summary>
		void SetRenderTargetFormat(DXGI_FORMAT format) { renderTargetFormat_ = format; }

		// --- 画面の情報・Present の設定 ---
		int32_t GetWidth()  const { return width_; }
		int32_t GetHeight() const { return height_; }

		/// <summary>
		/// Present の同期間隔。0で垂直同期を待ちません。
		/// </summary>
		/// <remarks>毎フレーム `FrameTimer::BeginFrame` が設定します。</remarks>
		void SetPresentSyncInterval(uint32_t interval) { presentSyncInterval_ = interval; }

		/// <summary>垂直同期を切ったとき、画面の書き換えを待たずに出せるか（ティアリング許可）</summary>
		bool IsTearingSupported() const { return tearingSupported_; }

	private:
		// --- 内部の処理 ---
		void InitializeDXGIDevice();
		void InitializeCommand();
		void InitializeSwapChain();
		void InitializeRenderTargets();
		void InitializeFence();

		// --- 持っている物 ---
		// 基盤オブジェクト
		Microsoft::WRL::ComPtr<ID3D12Device> device_;
		Microsoft::WRL::ComPtr<ID3D12Device5> device5_;
		bool raytracingSupported_ = false;
		Microsoft::WRL::ComPtr<IDXGIFactory7> dxgiFactory_;
		static inline bool useWarp_ = false;
		static inline bool gpuValidation_ = false;

		// コマンドオブジェクト
		Microsoft::WRL::ComPtr<ID3D12CommandQueue> commandQueue_;
		/// <summary>フレームごとのコマンドアロケータ（参考記事の FrameResourceManager）。GPU がそのフレームを終えてから使い直す</summary>
		std::array<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>, kFramesInFlight> commandAllocators_;
		/// <summary>そのフレームの最後に打ったフェンスの値（これが終われば、そのフレームの物は全部捨ててよい）</summary>
		std::array<uint64_t, kFramesInFlight> frameFenceValues_{};
		/// <summary>今記録しているフレームの枠（0 .. kFramesInFlight-1）</summary>
		uint32_t frameIndex_ = 0;
		uint64_t frameNumber_ = 1;
		FrameUploadRing uploadRing_;
		size_t uploadBytesLastFrame_ = 0;
		Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList_;

		// 画面出力オブジェクト
		Microsoft::WRL::ComPtr<IDXGISwapChain4> swapChain_;
		std::vector<GpuResource> backBuffers_;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;

		// シェーダリソース用ヒープ
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvDescriptorHeap;
		uint32_t descriptorSizeSRV;

		/// <summary>
		/// SRVヒープの総枠数。Initialize の srvHeapDesc.NumDescriptors と必ず一致させること。
		/// </summary>
		/// <remarks>
		/// テクスチャ1枚だけでなく、**インスタンシングを使う描画物が1つにつき1枠以上**取ります
		/// （`Primitive` が1枠、`GPUParticle` は UAV と SRV で4枠）。
		/// 弾ぶんのビームやエフェクトを並べるとすぐ100を超えるので、128では足りませんでした。
		/// ディスクリプタ自体は1枠32バイト程度なので、増やしても実質のコストはありません。
		/// </remarks>
		static constexpr uint32_t kMaxSrvCount = 1024;

		/// <summary>0 は ImGui のフォント用に予約（ImGuiManager.cpp）</summary>
		static constexpr uint32_t kReservedSrvCount = 1;

		/// <summary>まだ一度も使われていない枠の先頭</summary>
		uint32_t nextSrvIndex_ = kReservedSrvCount;

		/// <summary>返却済みで、即座に再利用してよい枠</summary>
		std::vector<uint32_t> freeSrvIndices_;

		/// <summary>フレームの枠ごとの「GPU が終わったら返す」SRV 枠。GPUの完了を待ってから freeSrvIndices_ へ移す</summary>
		std::array<std::vector<uint32_t>, kFramesInFlight> pendingSrvIndices_;
		size_t PendingSrvCount() const { size_t n = 0; for (const auto& v : pendingSrvIndices_) { n += v.size(); } return n; }

		/// <summary>その枠のフレームの GPU の仕事が終わった後に呼ぶ。返す・捨てるを全部実行する</summary>
		void RecycleFrame(uint32_t frameIndex);
		/// <summary>フェンスがこの値に届くまで待つ</summary>
		void WaitForFenceValue(uint64_t value);

		/// <summary>ReleaseAfterGpu で預かったもの。フェンス待ちの後に手放す</summary>
		std::array<std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>, kFramesInFlight> pendingReleases_;
		/// <summary>DeferDelete で預かったもの（枠ごと）</summary>
		std::array<std::vector<std::shared_ptr<void>>, kFramesInFlight> deferredDeletes_;

		// CPU-GPU同期オブジェクト
		Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
		uint64_t fenceValue_ = 0;
		HANDLE fenceEvent_ = nullptr;

		uint32_t presentSyncInterval_ = 1;

		/// <summary>
		/// ティアリングを許可できる環境か。
		/// </summary>
		/// <remarks>
		/// **これが無いと、垂直同期を切っても合成（DWM）に待たされることがあります。**
		/// 許可するにはスワップチェーンを作るときにフラグを立て、
		/// `ResizeBuffers` にも同じフラグを渡し続ける必要があります。
		/// </remarks>
		bool tearingSupported_ = false;
		UINT swapChainFlags_ = 0;

		// 画面情報
		int32_t width_ = 0;
		int32_t height_ = 0;
		DXGI_FORMAT renderTargetFormat_ = kDisplayFormat;
		D3D12_VIEWPORT viewport_{};
		D3D12_RECT scissorRect_{};

		// --- シングルトン ---
		// シングルトン化に伴うデストラクタの隠蔽。消せるのは instance（unique_ptr）だけ
		~GraphicsDevice() = default;
		friend struct std::default_delete<GraphicsDevice>;

		/// <summary>
		/// Destroy() でいつでも消せるよう unique_ptr で持つ（関数内 static だと、終了時のリーク検出より後に消える）
		/// </summary>
		static std::unique_ptr<GraphicsDevice> instance;

	public:
		/// <summary>
		/// 作れるのは GetInstance だけ、という印（パスキー）。外からは作れないので、コンストラクタを公開しても勝手には作れない。
		/// make_unique はコンストラクタが公開されていないと使えないため、この形にしている
		/// </summary>
		class ConstructionKey {
			ConstructionKey() = default;
			friend class GraphicsDevice;
		};
		explicit GraphicsDevice(ConstructionKey) {}
		GraphicsDevice(const GraphicsDevice&) = delete;
		GraphicsDevice& operator=(const GraphicsDevice&) = delete;
	};
}