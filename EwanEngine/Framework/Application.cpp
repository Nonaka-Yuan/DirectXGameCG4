#include "Application.h"
#include "EwanEngine.h"

namespace EwanEngine {

	namespace {
		bool g_restartRequested = false;

		/// <summary>
		/// ゲームが読んだものと、ゲームを指したまま残る状態をエンジン側から全部返します。
		/// </summary>
		/// <remarks>
		/// **ゲームの Finalize の後、GPUが止まっている状態で呼びます。**
		/// エンジンの素材（シェーダ・既定の白・既定の空・軸のモデル）とパイプラインは残します。
		/// </remarks>
		void UnloadGameResources() {
			Audio::GetInstance()->StopAllVoices();
			TextureManager::GetInstance()->UnloadGameTextures();
			Model::ClearGameCaches();

			// ゲームのカメラを指したまま残らないように
			AxisIndicator::GetInstance()->SetTargetCamera(nullptr);
			PrimitiveDrawer::GetInstance()->SetCamera(nullptr);
			PrimitiveDrawer::GetInstance()->Reset();
			ShapeDrawer::GetInstance()->Reset();
			PostEffect::GetInstance()->SetEffect(PostEffectType::kNone);
		}

		void StartGame(IGame& game) {
			SetGameRoot(game.GetAssetFolder());
			SetWindowTextW(WinApp::GetInstance()->GetHwnd(), game.GetTitle());
			game.Initialize();
			// 読み込みで積んだ転送を済ませてから始める
			DirectXCommon::GetInstance()->WaitForGPU();
		}

		void EndGame(std::unique_ptr<IGame>& game) {
			DirectXCommon::GetInstance()->WaitForGPU();
			game->Finalize();
			game.reset();
			UnloadGameResources();
		}

		void DrawEngineImGui() {
#ifdef USE_IMGUI
			// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
			ImGui::Begin("Engine");
			ImGui::Text("SRV in use : %u", DirectXCommon::GetInstance()->GetSrvInUseCount());
			ImGui::Text("Textures   : engine %zu / game %zu",
				TextureManager::GetInstance()->GetLoadedCount(true),
				TextureManager::GetInstance()->GetLoadedCount(false));
			// ImGui は UTF-8 を受け取る。generic_string() だと日本語のパスで例外になりうる
			const std::u8string root = GetGameRoot().generic_u8string();
			ImGui::TextDisabled("Game root  : %s", reinterpret_cast<const char*>(root.c_str()));

			if (ImGui::Button("Restart Game")) {
				RequestRestartGame();
			}
			ImGui::SetItemTooltip("Unload everything the game loaded and start it again.\n"
				"If the numbers above return to the same values, nothing leaked.");
			ImGui::End();
#endif
		}
	}

	void RequestRestartGame() {
		g_restartRequested = true;
	}

	int Run(const GameFactory& factory) {
		// **最初に作り、最後に消える位置に置きます。** 消えるときに生き残っているD3Dの物を報告します
		D3DResourceLeakChecker leakCheck;

		InitializeAssetPaths();

		std::unique_ptr<IGame> game = factory();

		// エンジンの初期化より前に。ログ・imgui.ini・エンジン素材の相対パスが作業ディレクトリ基準のため
		SetGameRoot(game->GetAssetFolder());

		Initialize(game->GetTitle(), kClientWidth, kClientHeight);

		DirectXCommon* dxCommon = DirectXCommon::GetInstance();
		WinApp* winApp = WinApp::GetInstance();
		ImGuiManager* imGuiManager = ImGuiManager::GetInstance();
		FrameTimer* frameTimer = FrameTimer::GetInstance();

		StartGame(*game);

#ifndef _DEBUG
		// 製品版はパネルが無いので、ウィンドウの中ではずっと消したままにします。
		// （Debugでは「Game」パネルの上に居るあいだだけ消します。下のループを見てください）
		winApp->SetCursorVisible(false);
#endif

		// ウィンドウの×ボタンが押されるまでループ
		while (Update()) {

			// 作り直しはフレームの頭で。前のフレームのGPUの仕事は PostDraw で待ち終わっています
			if (g_restartRequested) {
				g_restartRequested = false;
				EndGame(game);
				game = factory();
				StartGame(*game);
			}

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

			// デバッグ表示を先に。パネルで動かした値がそのフレームの更新へ効きます
			frameTimer->DrawImGui();
			DrawEngineImGui();
			game->DrawImGui();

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

				// 鳴り終わったボイスの片付け。画面に関係なく回します
				Audio::GetInstance()->Update();

				game->Update();

				if (game->WantsQuit()) {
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
			ImGui::Begin("Game");
			{
				// マウスカーソル。**ゲームの絵の上に居るあいだだけ消します。**
				// パネルの上では出したままにしないと、レイアウトを詰められません
				// （どこを掴んでいるか見えなくなります）
				winApp->SetCursorVisible(!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows));

				const ImVec2 viewportSize = ImGui::GetContentRegionAvail();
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
			//   ① ゲームの絵を RenderTexture(A) へ描く
			//   ② A にポストエフェクトをかけて RenderTexture(B) へ書き出す
			//   ③ B を Swapchain へコピーする（Debugではその上にImGuiを重ねる）
			//
			// ImGuiの「Game」ビューも②の結果(B)を貼るので、パネルの中にも効果が乗ります。
			// Debugでは③のコピーがImGuiのドックスペースに隠れて見えませんが、
			// 経路を1本に保つほうが値打ちがあるので毎フレーム通しています
			// -------------------------------------------------

			// ① ゲームの絵をRenderTextureへ
			dxCommon->PreDrawToOffscreen();
			game->Draw();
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

		EndGame(game);
		EwanEngine::Finalize();

		return 0;
	}
}
