#include "EwanEngine\EwanEngine.h"
#include <format>
#include <numbers>
#include "Game/Scene/SceneManager.h"
#include "Game/Sound/SoundPlayer.h"
#include <GlobalVariables.h>

using namespace EwanEngine;
using namespace MyMath;

// Windowsアプリのエントリーポイント
int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
	D3DResourceLeakChecker leakCheck;

	// ===============================
	// 1. エンジン初期化
	// ===============================
	Initialize(L"THRUST LIMIT", 1920, 1080);

	// DirectX基盤の初期化
	DirectXCommon* dxCommon = DirectXCommon::GetInstance();
	WinApp* winApp = WinApp::GetInstance();

	// 起動時に自動でボーダーレスフルスクリーン化
	winApp->ToggleFullscreen();

	// ImGuiの初期化
	ImGuiManager* imGuiManager = ImGuiManager::GetInstance();

	// グローバル変数の読み込み
	GlobalVariables::GetInstance()->LoadFiles();

	// 音の表を読んで、全部の音を先に読み込む。**鳴らす瞬間に読むと、その場で引っかかります**。
	// 無いファイルはその id が鳴らないだけなので、音源が揃う前でも起動できます
	SoundPlayer::GetInstance()->Initialize();

	// ===============================
	// 2. ゲームシーンの生成と初期化
	// ===============================
	// シーンの流れ（タイトル → 戦闘 → 結果）。戦場はこの中で1度だけ組み立てられ、
	// アプリが終わるまで生き続けます（やり直しは Reset で、作り直しません）
	SceneManager* sceneManager = new SceneManager();
	sceneManager->Initialize();

	dxCommon->WaitForGPU();

#ifndef _DEBUG
	// 製品版はパネルが無いので、ウィンドウの中ではずっと消したままにします。
	// （Debugでは「Game」パネルの上に居るあいだだけ消します。下のループを見てください）
	winApp->SetCursorVisible(false);
#endif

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

		// 音。**画面に関係なく毎フレーム回します**（鳴り終わったボイスの片付けと、
		// BGMのフェードがここで進みます。タイトルや結果でも止まりません）
		Audio::GetInstance()->Update();
		SoundPlayer::GetInstance()->Update();

		/*GlobalVariables::GetInstance()->Update();*/

		// デバッグ表示を先に。パネルで動かした値がそのフレームの更新へ効きます
		// （以前 GameScene::Update の先頭で ImGui を積んでいたのと同じ順番）
		sceneManager->DrawImGui();

		sceneManager->Update();

		// タイトルで「やめる」を選んだら抜ける
		if (sceneManager->WantsQuit()) {
			break;
		}

#ifdef _DEBUG



		ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());

		// --- ゲーム画面を表示するビューポートウィンドウ ---
		ImVec2 viewportSize;
		ImGui::Begin("Game");
		{
			// マウスカーソル。**ゲームの絵の上に居るあいだだけ消します。**
			// パネルの上では出したままにしないと、レイアウトを詰められません
			// （どこを掴んでいるか見えなくなります）
			winApp->SetCursorVisible(!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows));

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

		sceneManager->Draw();

		dxCommon->PostDrawToOffscreen();

		dxCommon->PreDraw();

		imGuiManager->Draw();

		dxCommon->PostDraw();
#else
		// -------------------------------------------------
		// [Release] 今まで通り、直接バックバッファへ描画
		// -------------------------------------------------
		dxCommon->PreDraw();

		sceneManager->Draw();

		dxCommon->PostDraw();
#endif
	}

	dxCommon->WaitForGPU();
	delete sceneManager;

	// 音のバッファを返してから、エンジン（XAudio2）を落とす
	SoundPlayer::GetInstance()->Finalize();

	EwanEngine::Finalize();

	return 0;
}