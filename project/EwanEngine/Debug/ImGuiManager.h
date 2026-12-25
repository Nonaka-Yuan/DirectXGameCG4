#pragma once
#include "Base/GraphicsDevice.h"

#ifdef USE_IMGUI
#include <d3d12.h>
#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_impl_dx12.h"
#include "externals/imgui/imgui_impl_win32.h"
#include <wrl.h>
#endif

namespace EwanEngine {

	/// <summary>
	/// デバッグパラメータの調整やエディタ機能を提供する ImGui の初期化、
	/// 受付、および描画コマンドのインジェクションを統括するマネージャクラス。
	/// </summary>
	class ImGuiManager {
	public:
		// --- 初期化・終了 ---
		/// <summary>
		/// ImGuiManager の唯一のインスタンスを取得します（シングルトンパターン）。
		/// </summary>
		/// <returns>ImGuiManager のインスタンスポインタ</returns>
		static ImGuiManager* GetInstance();

		/// <summary>
		/// ImGuiコンテキストの作成、テーマ設定、およびWin32 / DirectX12プラットフォーム独自の
		/// バックエンド初期化を行います。汎用SRVヒープの特定スロットをImGui用にバインドします。
		/// </summary>
		void Initialize();

		/// <summary>
		/// ImGuiの各種バックエンドをシャットダウンし、コンテキストを破棄してメモリ資源を解放します。
		/// </summary>
		void Finalize();

		// --- 毎フレーム ---
		/// <summary>
		/// 1フレームの始まりに呼び出し、各種入力デバイスの状態を同期してImGuiの新フレームを開始します。
		/// 本関数を呼んだ後から End() を呼ぶまでの間に ImGui::Begin() などのUI定義を行います。
		/// </summary>
		void Begin();

		/// <summary>
		/// UI定義の受付を終了し、内部的な頂点バッファおよびコマンドのビルド（RenderDrawData用のデータ生成）を行います。
		/// ※この段階ではまだGPUへコマンドは積まれません。
		/// </summary>
		void End();

		/// <summary>
		/// End() によってビルドされたUIの描画データを、GraphicsDeviceのメインコマンドリストに登録（記録）します。
		/// レンダーターゲットへの直接描画となるため、ゲーム画面の描画後・パイプラインの最終段付近で呼び出してください。
		/// </summary>
		void Draw();

		// --- 文字の大きさ ---
		/// <summary>エディタの文字の大きさ（画素）。imgui.ini に覚える。既定 16</summary>
		static float GetFontSize();
		static void SetFontSize(float size);
		static constexpr float kMinFontSize = 12.0f;
		static constexpr float kMaxFontSize = 28.0f;

	private:
		// --- シングルトン ---
		// シングルトン運用のための隠蔽
		ImGuiManager() = default;
		~ImGuiManager() = default;
		ImGuiManager(const ImGuiManager&) = delete;
		ImGuiManager& operator=(const ImGuiManager&) = delete;

		// --- 持っている物 ---
#ifdef USE_IMGUI
		// エンジン更新用のキャッシュ参照ポインタ
		GraphicsDevice* graphicsDevice_ = nullptr;

		// 自前で別個にテクスチャ用ヒープなどを確保・拡張する場合に使用する予約コンポーネント
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
#endif
	};
} // namespace EwanEngine