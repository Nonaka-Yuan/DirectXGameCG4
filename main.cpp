#include "EwanEngine\EwanEngine.h"
#include <format>
#include <numbers>
#include "GameScene.h"
#include <GlobalVariables.h>

using namespace EwanEngine;
using namespace MyMath;

// Windowsアプリのエントリーポイント
int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
	D3DResourceLeakChecker leakCheck;

	// ===============================
	// 1. エンジン初期化
	// ===============================
	Initialize(L"CG2", 1920, 1080);

	// DirectX基盤の初期化
	DirectXCommon* dxCommon = DirectXCommon::GetInstance();
	WinApp* winApp = WinApp::GetInstance();

	// 起動時に自動でボーダーレスフルスクリーン化
	winApp->ToggleFullscreen();

	// ImGuiの初期化
	ImGuiManager* imGuiManager = ImGuiManager::GetInstance();

	// グローバル変数の読み込み
	GlobalVariables::GetInstance()->LoadFiles();

	// ===============================
	// 2. ゲームシーンの生成と初期化
	// ===============================
	GameScene* gameScene = new GameScene();
	gameScene->Initialize();

	dxCommon->WaitForGPU();

	// ウィンドウの×ボタンが押されるまでループ
	while (Update()) {

		// -------------------------------------------------
		// ウィンドウリサイズ処理（フルスクリーン切り替え含む）
		// WM_SIZE が来たタイミングでフラグが立つので、
		// フレームの先頭でスワップチェーンを再構築する
		// -------------------------------------------------
		if (winApp->IsSizeDirty()) {
			dxCommon->ResizeBuffers(
				winApp->GetPendingWidth(),
				winApp->GetPendingHeight());
			winApp->ClearSizeDirty();
		}

		// F11 でボーダーレスフルスクリーン切り替え
		if (Input::GetInstance()->TriggerKey(DIK_F11)) {
			winApp->ToggleFullscreen();
		}

		///=== 更新処理 ===///
		imGuiManager->Begin();

		// 入力の更新
		Input::GetInstance()->Update();

		/*GlobalVariables::GetInstance()->Update();*/

		gameScene->Update();

#ifdef _DEBUG



		ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());

		// --- ゲーム画面を表示するビューポートウィンドウ ---
		ImVec2 viewportSize;
		ImGui::Begin("Game");
		{
			viewportSize = ImGui::GetContentRegionAvail();
			ImTextureID texId = (ImTextureID)dxCommon->GetSurfaceSRV().ptr;
			ImGui::Image(texId, viewportSize);
		}
		ImGui::End();

#endif 

		imGuiManager->End();

		///=== 描画処理 ===///
#ifdef USE_IMGUI
		// -------------------------------------------------
		// [Debug] シーン全部をOffscreenへ描画 → ImGui::Imageで表示
		// -------------------------------------------------
		dxCommon->PreDrawToOffscreen();

		gameScene->Draw();

		dxCommon->PostDrawToOffscreen();

		dxCommon->PreDraw();

		imGuiManager->Draw();

		dxCommon->PostDraw();
#else
		// -------------------------------------------------
		// [Release] 今まで通り、直接バックバッファへ描画
		// -------------------------------------------------
		dxCommon->PreDraw();

		gameScene->Draw();

		dxCommon->PostDraw();
#endif
	}

	dxCommon->WaitForGPU();
	delete gameScene;

	EwanEngine::Finalize();

	return 0;
}