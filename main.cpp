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

	FrameTimer* frameTimer = FrameTimer::GetInstance();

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

		// 今回の描画までに回す更新の回数（60Hz固定）。
		// 144Hzのモニタなら0回の描画もあり、そのときは同じ状態をもう一度描くだけです
		const int updateCount = frameTimer->BeginFrame();

		///=== 更新処理 ===///
		imGuiManager->Begin();

		/*GlobalVariables::GetInstance()->Update();*/

		// デバッグ表示を先に。パネルで動かした値がそのフレームの更新へ効きます
		// （以前 GameScene::Update の先頭で ImGui を積んでいたのと同じ順番）
		frameTimer->DrawImGui();
		sceneManager->DrawImGui();

		// 画面全体にかける効果の切り替え（Releaseでは何もしません）
		PostEffect::GetInstance()->DrawImGui();

		// 入力と音は**更新1回ごと**に進めます（描画ごとではありません）。
		// 描画ごとに入力を読むと、更新の無い描画で「押した瞬間」を取りこぼし、
		// 1回の描画で2回更新したときは同じ押下を2回拾います
		bool wantsQuit = false;
		for (int i = 0; i < updateCount; ++i) {
			Input::GetInstance()->Update();

			// F11 でボーダーレスフルスクリーン切り替え
			if (Input::GetInstance()->TriggerKey(DIK_F11)) {
				winApp->ToggleFullscreen();
			}

			// 音。**画面に関係なく回します**（鳴り終わったボイスの片付けと、
			// BGMのフェードがここで進みます。タイトルや結果でも止まりません）
			Audio::GetInstance()->Update();
			SoundPlayer::GetInstance()->Update();

			sceneManager->Update();

			// タイトルで「やめる」を選んだら抜ける
			if (sceneManager->WantsQuit()) {
				wantsQuit = true;
				break;
			}
		}
		if (wantsQuit) {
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
			ImTextureID texId = (ImTextureID)dxCommon->GetPostEffectSRV().ptr;
			ImGui::Image(texId, viewportSize);
		}
		ImGui::End();

#endif 

		imGuiManager->End();

		///=== 描画処理 ===///
		// -------------------------------------------------
		// DebugでもReleaseでも同じ経路を通します。経路が分かれていると
		// 「Debugで見えていたのにReleaseでは違う」が原理的に起こるためです。
		//
		//   ① シーン全部を RenderTexture(A) へ描く
		//   ② A にポストエフェクトをかけて RenderTexture(B) へ書き出す
		//   ③ B を Swapchain へコピーする（Debugではその上にImGuiを重ねる）
		//
		// ImGuiの「Game」ビューも②の結果(B)を貼るので、パネルの中にも効果が乗ります。
		// Debugでは③のコピーがImGuiのドックスペースに隠れて見えませんが、
		// 経路を1本に保つほうが値打ちがあるので毎フレーム通しています
		// -------------------------------------------------

		// ① シーンをRenderTextureへ
		dxCommon->PreDrawToOffscreen();

		sceneManager->Draw();

		dxCommon->PostDrawToOffscreen();

		// ② ポストエフェクト（効果なしのときは素通しのコピー）
		dxCommon->PreDrawToPostEffect();

		PostEffect::GetInstance()->Draw(dxCommon->GetSurfaceSRV());

		dxCommon->PostDrawToPostEffect();

		// ③ 画面へ。ImGuiManager::Draw は Release では何もしません
		dxCommon->PreDraw();

		PostEffect::GetInstance()->Draw(PostEffectType::kNone, dxCommon->GetPostEffectSRV());

		imGuiManager->Draw();

		dxCommon->PostDraw();

		// 描画の上限（設定したときだけ）。垂直同期を切ったときに効きます
		frameTimer->EndFrame();
	}

	dxCommon->WaitForGPU();
	delete sceneManager;

	// 音のバッファを返してから、エンジン（XAudio2）を落とす
	SoundPlayer::GetInstance()->Finalize();

	EwanEngine::Finalize();

	return 0;
}