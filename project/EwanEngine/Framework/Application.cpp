#include "Application.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "EwanEngine.h"
#include "EwanEngine/Debug/LivePP.h"
#include "Debug/RemoteConsole.h"
#include "Base/GpuCheck.h"
#include "Framework/EngineCommands.h"
#include "Framework/EngineContext.h"
#include "Framework/LaunchOptions.h"
#include "Framework/TestRunner.h"
#include "Graphics/SceneRenderTargets.h"
#include "Graphics/TextureCapture.h"
#include "Debug/HelpMenu.h"
#include "Debug/PackageWindow.h"
#include "Debug/CommandPalette.h"
#include "Debug/EditorPanels.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui_internal.h"
#endif

namespace EwanEngine {

	namespace {
		//=============================================================================
		// 内部の状態と道具
		//=============================================================================


		bool g_restartRequested = false;

		GameViewRect g_gameViewRect;
		/// <summary>
		/// ゲームの絵の上でもカーソルを出すか。**既定は出す**（2026-10-30。エディタで絵の上をクリック・ドラッグするのに見えないと困るため）。
		/// 消したいゲーム（照準を自分で描くなど）は SetGameViewCursorVisible(false) を呼ぶ（Convoy はそうしている）
		/// </summary>
		bool g_isGameViewCursorVisible = true;
		// SetWindowTitle で変えたタイトルと、そのときのゲームのフォルダ（別のゲームでは使わない）
		std::wstring g_titleOverride;
		std::filesystem::path g_titleOverrideRoot;

		// ===== カーソルが絵の中にあるか =====
		/// <summary>カーソルがメインウィンドウのクライアント領域の rect の中にあるか</summary>
		bool IsCursorInside(const GameViewRect& rect) {
			POINT point{};
			if (!GetCursorPos(&point) || !ScreenToClient(WinApp::GetInstance()->GetHwnd(), &point)) {
				return false;
			}
			return point.x >= rect.left && point.y >= rect.top
				&& point.x < rect.left + rect.width && point.y < rect.top + rect.height;
		}

#ifdef USE_IMGUI
		// ===== 既定のパネル配置を組む =====
		/// <summary>
		/// 既定のパネル配置。左に「Game」、右にそれ以外のパネルをタブで重ねます。
		/// </summary>
		/// <remarks>
		/// **そのゲームに imgui.ini が無いとき（Debug で初めて起動したとき）だけ**組みます。
		/// 無いと全部のパネルが同じ位置に重なって出て、ゲームの絵が隠れます。
		/// 一度保存された配置には触りません。
		/// </remarks>
		void BuildDefaultDockLayout(ImGuiID dockspaceId) {
			ImGui::DockBuilderRemoveNode(dockspaceId);
			ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
			ImGui::DockBuilderSetNodeSize(dockspaceId, ImGui::GetMainViewport()->WorkSize);

			ImGuiID right = 0;
			const ImGuiID left = ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Left, 0.75f, nullptr, &right);
			ImGui::DockBuilderDockWindow("Game", left);

			// 前のフレームに出ていたパネルを全部右へ。ゲームのパネルの名前はエンジンからは分からないので、並んでいるものから拾う
			for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows) {
				const bool isPanel = window->WasActive
					&& (window->Flags & (ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_NoDocking)) == 0
					&& std::strcmp(window->Name, "Game") != 0
					&& std::strcmp(window->Name, "Debug##Default") != 0
					&& std::strcmp(window->Name, "gizmo") != 0; // ImGuizmo の透明な全画面の窓（ギズモの描き先）
				if (isPanel) {
					ImGui::DockBuilderDockWindow(window->Name, right);
				}
			}
			ImGui::DockBuilderFinish(dockspaceId);
		}
#endif

		// ===== ゲームが読んだ物を返す =====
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

		// ===== ゲームを始める =====
		void StartGame(IGame& game) {
			SetGameRoot(game.GetAssetFolder());
			const bool overridden = !g_titleOverride.empty() && g_titleOverrideRoot == GetGameRoot();
			SetWindowTextW(WinApp::GetInstance()->GetHwnd(), overridden ? g_titleOverride.c_str() : game.GetTitle());
			game.Initialize();
			// 読み込みで積んだ転送を済ませてから始める
			GraphicsDevice::GetInstance()->WaitForGPU();
		}

		// ===== ゲームを終える =====
		void EndGame(std::unique_ptr<IGame>& game) {
			GraphicsDevice::GetInstance()->WaitForGPU();
			game->Finalize();
			game.reset();
			UnloadGameResources();
		}

		// ===== Engine パネル =====
		void DrawEngineImGui() {
#ifdef USE_IMGUI
			// 操作の言葉は日本語、データの名前（部品・キー）とパネルの名前は英語（docs/design/editor.md）
			if (!EditorPanels::Begin("Engine")) { return; }
			ImGui::Text("使っている SRV: %u", GraphicsDevice::GetInstance()->GetSrvInUseCount());
			ImGui::Text("テクスチャ: エンジン %zu / ゲーム %zu",
				TextureManager::GetInstance()->GetLoadedCount(true),
				TextureManager::GetInstance()->GetLoadedCount(false));
			// ImGui は UTF-8 を受け取る。generic_string() だと日本語のパスで例外になりうる
			const std::u8string root = GetGameRoot().generic_u8string();
			ImGui::TextDisabled("ゲームのフォルダ: %s", reinterpret_cast<const char*>(root.c_str()));

			if (ImGui::Button("ゲームを作り直す")) {
				RequestRestartGame();
			}
			ImGui::SetItemTooltip("ゲームが読んだ物を全部捨てて、最初から始め直します。\n"
				"上の数が同じ値に戻れば、捨て忘れはありません。");

			ImGui::SeparatorText("エディタ");
			float fontSize = ImGuiManager::GetFontSize();
			ImGui::SetNextItemWidth(160.0f);
			if (ImGui::DragFloat("文字の大きさ", &fontSize, 0.1f, ImGuiManager::kMinFontSize, ImGuiManager::kMaxFontSize, "%.0f", ImGuiSliderFlags_AlwaysClamp)) {
				ImGuiManager::SetFontSize(std::round(fontSize));
			}
			ImGui::SetItemTooltip("エディタの字の大きさ（画素）。imgui.ini に覚えます");
			ImGui::End();
#endif
		}
	}

	//=============================================================================
	// ゲームから呼ぶ窓口
	//=============================================================================


	// ===== ゲームの作り直しを予約する =====
	void RequestRestartGame() {
		g_restartRequested = true;
	}

	// ===== ゲームの絵の場所 =====
	const GameViewRect& GetGameViewRect() {
		return g_gameViewRect;
	}

	// ===== 絵の中のカーソルの位置 =====
	bool GetGameViewCursor(float& u, float& v) {
		const GameViewRect& rect = g_gameViewRect;
		if (rect.width <= 0.0f || rect.height <= 0.0f) { return false; }
		POINT point{};
		if (!GetCursorPos(&point) || !ScreenToClient(WinApp::GetInstance()->GetHwnd(), &point)) { return false; }
		u = (static_cast<float>(point.x) - rect.left) / rect.width;
		v = (static_cast<float>(point.y) - rect.top) / rect.height;
		// Debug では、パネルの上（絵の外・ほかの窓が重なっている所）なら読まない
		return rect.isHovered && u >= 0.0f && v >= 0.0f && u < 1.0f && v < 1.0f;
	}

	// ===== 絵の上でカーソルを出すか =====
	void SetGameViewCursorVisible(bool visible) {
		g_isGameViewCursorVisible = visible;
	}

	// ===== タイトルバーの文字を変える =====
	void SetWindowTitle(const std::wstring& title) {
		g_titleOverride = title;
		g_titleOverrideRoot = GetGameRoot();
		SetWindowTextW(WinApp::GetInstance()->GetHwnd(), title.c_str());
	}

	//=============================================================================
	// メインループ
	//=============================================================================


	// ===== エンジンを起動してゲームを回す =====
	int Run(const GameFactory& factory) {
		// **最初に作り、最後に消える位置に置きます。** 消えるときに生き残っているD3Dの物を報告します
		D3DResourceLeakChecker leakCheck;

		// --- 起動の引数とゲームを作る ---
		ParseLaunchOptions();
		const LaunchOptions& options = GetLaunchOptions();

		InitializeAssetPaths();

		// ゲームの生成より前に。差し替えの対象になるのは、接続してから後ろで動くコードです
		LivePP::Start();

		std::unique_ptr<IGame> game = factory();

		// エンジンの初期化より前に。ログ・imgui.ini・エンジン素材の相対パスが作業ディレクトリ基準のため
		SetGameRoot(game->GetAssetFolder());

#ifdef USE_IMGUI
		// パネルの配置がまだ保存されていないゲーム。最初の数フレームで既定の配置を組みます
		bool buildsDefaultLayout = !std::filesystem::exists("imgui.ini");
		ImGuiID dockspaceId = 0;
#endif

		// --- エンジンの初期化 ---
		GraphicsDevice::UseWarpAdapter(options.warp);
		GraphicsDevice::UseGpuValidation(options.gpuValidation);
		// WARP（ソフトウェアの GPU）は描く画素の数でほぼ時間が決まる。CI の自動テストが時間内に終わるよう、縦横半分（画素は 1/4）で描く。
		// UI は画面の高さに合わせて伸縮し、クリックで選ぶのも 0〜1 の位置なので、結果は変わらない
		const int32_t clientDivisor = options.warp ? 2 : 1;
		Initialize(game->GetTitle(), kClientWidth / clientDivisor, kClientHeight / clientDivisor);

		GraphicsDevice* graphicsDevice = GraphicsDevice::GetInstance();
		SceneRenderTargets& sceneTargets = EngineContext::Get().SceneTargets();
		WinApp* winApp = WinApp::GetInstance();
		ImGuiManager* imGuiManager = ImGuiManager::GetInstance();
		FrameTimer* frameTimer = FrameTimer::GetInstance();

#ifdef USE_IMGUI
		// imgui.ini が無いゲームは、エンジンの配置のテンプレで始める（無ければ下の BuildDefaultDockLayout で組む）。最初の NewFrame より前に読む
		if (buildsDefaultLayout && EditorPanels::LoadLayoutTemplateNow()) { buildsDefaultLayout = false; }
#endif

		// --- ゲームを始めて、窓口・テストを用意する ---
		StartGame(*game);

		// 外からの操作の窓口（Debug / Development だけ。Release では何もしない）
		RemoteConsole::Start(options.pipeName);
		EngineCommands::RegisterAll(game->GetTitle());
		// コマンドパレットの命令の表と、その窓口の命令（palette.* / editor.panel）
		CommandPalette::Initialize();
		// 配布物を作る窓（File →「配布物を作る...」）の命令
		PackageWindow::Initialize();
		if (options.smoke) {
			Log("[Smoke] running " + std::to_string(options.smokeFrames) + " frames\n");
		}
		const bool testing = !options.test.empty();
		if (testing) { TestRunner::Load(options.test); }

		// 起動時だけ。ゲームの作り直し（Restart Game）では今の状態を変えない。起動テストと自動テストはウィンドウのまま
		if (!options.smoke && !testing && game->StartsFullscreen() && !winApp->IsFullscreen()) {
			winApp->ToggleFullscreen();
		}

#ifndef _DEBUG
		// 製品版はパネルが無いので、ウィンドウの中は全部ゲームの絵。出すかどうかは SetGameViewCursorVisible の値のまま
		// （Debugでは「Game」パネルの上に居るあいだだけ、この値に従います。下のループを見てください）
		winApp->SetCursorVisible(g_isGameViewCursorVisible);
#endif

		// ウィンドウの×ボタンが押されるまでループ
		while (Update()) {

			// --- フレームの頭（差し替え・作り直し・外からの命令） ---
			// Live++ の差し替えはフレームの頭で（前のフレームのGPUの仕事は PostDraw で待ち終わっている）
			LivePP::Update();

			// 作り直しはフレームの頭で。前のフレームのGPUの仕事は PostDraw で待ち終わっています
			if (g_restartRequested) {
				g_restartRequested = false;
				EndGame(game);
				game = factory();
				StartGame(*game);
			}

			// 外からの命令はフレームの頭で（ゲームの更新より前。構造を変えてよい所）
			EngineCommands::BeginFrame();
			RemoteConsole::Poll();
			// 自動テストの台本も同じ所で進める（命令を実行してよい所）
			if (testing) {
				TestRunner::Tick();
				if (!TestRunner::IsRunning()) { break; }
			}
			// コマンドパレットで前のフレームに選んだ命令も、ここで実行する（窓口の命令と同じ所）
			CommandPalette::RunPending();

			// --- ウィンドウの大きさの変更（フルスクリーン切り替え含む） ---
			// WM_SIZE が来たタイミングでフラグが立つので、
			// フレームの先頭でスワップチェーンを再構築する
			if (winApp->IsSizeDirty()) {
				graphicsDevice->ResizeBuffers(
					winApp->GetPendingWidth(),
					winApp->GetPendingHeight());
				sceneTargets.Resize(graphicsDevice->GetWidth(), graphicsDevice->GetHeight());
				winApp->ClearSizeDirty();
			}

			// --- 更新 ---
			// 今回の描画までに回す更新の回数（60Hz固定）。
			// 144Hzのモニタなら0回の描画もあり、そのときは同じ状態をもう一度描くだけです
			// 自動テストの間はちょうど1回（台本の wait: N を、機械の速さによらず N 回の更新にするため）
			const int timedUpdates = frameTimer->BeginFrame();
			const int updateCount = testing ? 1 : timedUpdates;

			// 配置のテンプレの保存・戻すは、フレームの間（NewFrame の前）に
			EditorPanels::ApplyLayoutRequests();
			imGuiManager->Begin();

#ifdef USE_IMGUI
			// 既定の配置は2フレーム目の頭で組む。1フレーム目で全部のパネルが一度出て名前が揃っており、
			// かつこのフレームのパネルはまだ1つも出ていない（出した後に組んでも、その窓には効きません）
			if (buildsDefaultLayout && dockspaceId != 0) {
				BuildDefaultDockLayout(dockspaceId);
				buildsDefaultLayout = false;
			}

			// 画面の上のメニューバー（File・Scene など。中身はゲームが決める）。ドックスペースより先に出すと、その分だけドックスペースが下がる
			if (ImGui::BeginMainMenuBar()) {
				game->DrawMainMenu();
				// パネルの出し入れとコマンドパレット
				EditorPanels::DrawWindowMenu();
				// 最後に Help（ゲームの作り方の手引きを開く）
				HelpMenu::Draw();
				ImGui::EndMainMenuBar();
			}

			// **ドックスペースはどのパネルよりも先に出します。** 後に出すと、そこへドックしたパネルが外れます
			dockspaceId = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());

			// Ctrl+Shift+P でコマンドパレット（どのゲームでも。P だけで開くのはエディタ（SceneEditor）が、再生中かを見て決める）
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P)) { CommandPalette::Toggle(); }
#endif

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

				// F11 でボーダーレスフルスクリーン切り替え。Ctrl+Alt+F11 は Live++ の差し替えなので反応しない
				Input* input = Input::GetInstance();
				const bool isLivePPChord = (input->PushKey(DIK_LCONTROL) || input->PushKey(DIK_RCONTROL))
					&& (input->PushKey(DIK_LALT) || input->PushKey(DIK_RALT));
				if (input->TriggerKey(DIK_F11) && !isLivePPChord) {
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

			// --- ゲーム画面を表示するビューポートウィンドウ ---
#ifdef _DEBUG
			// 前のフレームでギズモがマウスを使っていたら、絵の上のクリックをギズモに渡す（下の見えないボタンを参照）
			const bool overlayWantsMouse = game->GameViewOverlayWantsMouse();
			// Game は閉じられない（ゲームの絵の置き場）
			EditorPanels::Begin("Game", overlayWantsMouse ? ImGuiWindowFlags_NoMove : 0, false);
			{
				// 絵の上の1行（再生・停止のボタン）。置いた分だけ、下の絵の場所が狭くなる
				game->DrawGameViewToolbar();

				// **描画先の縦横比を保ったまま枠に収めます。** 枠いっぱいに伸ばすと、
				// 球が卵形に見えるなど、ゲームが正しく描いた形がこのパネルの中だけで歪みます。
				// 余った分は上下か左右に残し、絵は真ん中に置きます
				const ImVec2 available = ImGui::GetContentRegionAvail();
				const float targetAspect = static_cast<float>(graphicsDevice->GetWidth()) / static_cast<float>(graphicsDevice->GetHeight());
				bool isImageHovered = false;

				if (available.x > 0.0f && available.y > 0.0f) {
					ImVec2 imageSize = available;
					if (available.x / available.y > targetAspect) {
						imageSize.x = available.y * targetAspect; // 枠のほうが横長。左右に余白
					} else {
						imageSize.y = available.x / targetAspect; // 枠のほうが縦長。上下に余白
					}

					const ImVec2 cursor = ImGui::GetCursorPos();
					ImGui::SetCursorPos(ImVec2(
						cursor.x + (available.x - imageSize.x) * 0.5f,
						cursor.y + (available.y - imageSize.y) * 0.5f));

					// 絵の上のクリック・ドラッグは見えないボタンで受け止める。ただの Image だと、
					// 絵の上でドラッグしたときにパネルを掴んだ扱いになり、ゲームがマウスで操作できない（エディタなど）
					// 後から絵の上に置く物（エディタの道具の帯）がクリックを受けられるように、重なりを許す
					// ただしエディタのギズモの上（前のフレーム）では置かない。ImGuizmo は「ImGui のほかの物の上ではない」ときだけ
					// 掴み始めるので、ボタンがあると掴めない。その間は、パネルが掴まれないよう窓を動かせなくしておく（Begin の flags）
					if (overlayWantsMouse) {
						ImGui::Dummy(imageSize);
						isImageHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
							&& ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
					} else {
						ImGui::SetNextItemAllowOverlap();
						ImGui::InvisibleButton("##GameView", imageSize,
							ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
						isImageHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
					}
					const ImVec2 imageMin = ImGui::GetItemRectMin();
					const ImVec2 imageMax = ImGui::GetItemRectMax();
					ImTextureID texId = (ImTextureID)sceneTargets.GetFinalSrv().ptr;
					ImGui::GetWindowDrawList()->AddImage(texId, imageMin, imageMax);
					// エディタのギズモなどを絵の上に重ねる（ゲームが決める）
					game->DrawGameViewOverlay(imageMin.x, imageMin.y, imageSize.x, imageSize.y);

					// 次のフレームのゲームが、カーソルを絵の中の位置に直せるように残す
					g_gameViewRect = { imageMin.x, imageMin.y, imageSize.x, imageSize.y, isImageHovered };
				} else {
					g_gameViewRect = {};
				}

				// マウスカーソル。**ゲームの絵の上に居るあいだだけ消します。**
				// 余白やパネルの上では出したままにしないと、レイアウトを詰められません
				// （どこを掴んでいるか見えなくなります）
				winApp->SetCursorVisible(!isImageHovered || g_isGameViewCursorVisible);
			}
			ImGui::End();
#else
			// 製品版は絵がウィンドウ全体に出ている
			g_gameViewRect.left = 0.0f;
			g_gameViewRect.top = 0.0f;
			g_gameViewRect.width = static_cast<float>(graphicsDevice->GetWidth());
			g_gameViewRect.height = static_cast<float>(graphicsDevice->GetHeight());
			g_gameViewRect.isHovered = IsCursorInside(g_gameViewRect);
			winApp->SetCursorVisible(g_isGameViewCursorVisible);
#endif

			// 配布物を作る窓（閉じていても、走っている node の出力はここで受け取る）
			PackageWindow::Draw();

			// コマンドパレットはどのパネルよりも上に（最後に描く）
			CommandPalette::Draw();

			imGuiManager->End();

			// --- 描画 ---
			// DebugでもReleaseでも同じ経路を通します。経路が分かれていると
			// 「Debugで見えていたのにReleaseでは違う」が原理的に起こるためです。
			//
			//   ① ゲームの絵を RenderTexture(A) へ描く
			//   ② A（HDR）にブルーム・トーンマップをかけて RenderTexture(B)（画面の絵）へ書き出し、その上に UI を描く
			//   ③ B を Swapchain へコピーする（Debugではその上にImGuiを重ねる）
			//
			// ImGuiの「Game」ビューも②の結果(B)を貼るので、パネルの中にも効果が乗ります。
			// Debugでは③のコピーがImGuiのドックスペースに隠れて見えませんが、
			// 経路を1本に保つほうが値打ちがあるので毎フレーム通しています

			// ① ゲームの絵をRenderTextureへ
			sceneTargets.BeginScene();
			game->Draw();
			// デバッグの線は、どのシステムが積んだものもここでまとめて描く（システムの並び順に左右されないように）。
			// カメラは RenderSystem が渡す。渡されなかったフレームは描かない
			PrimitiveDrawer::GetInstance()->ExecuteDraw();
			PrimitiveDrawer::GetInstance()->Reset();
			sceneTargets.EndScene();

			// ② HDR のゲームの絵 → 画面の絵（ブルーム・トーンマップ。決まりを受け取らなかったフレームは素通し）。
			//    その上に画面の 2D（UI・場面の切り替え）を描く。トーンマップの後なので、UI の色は丸められない
			HdrPostProcess::GetInstance()->Resolve(sceneTargets, PostEffect::GetInstance()->GetEffect() == PostEffectType::kGrayscale);
			game->DrawUI();
			sceneTargets.EndFinal();

			// 最終の絵ができた所。起動テストの最後のフレームと、screenshot の命令はここで取り込む
			if (options.smoke && !options.screenshot.empty() && EngineCommands::GetRenderedFrames() == options.smokeFrames) {
				std::string error;
				if (SaveTextureToPng(sceneTargets.GetFinalImage(), options.screenshot, error)) {
					Log("[Smoke] screenshot: " + ConvertString(options.screenshot) + "\n");
				} else {
					ReportProblem("[Smoke] screenshot failed: " + error);
				}
			}
			EngineCommands::AfterFinalImage();

			// ③ 画面へ。ImGuiManager::Draw は Release では何もしません
			graphicsDevice->PreDraw();
			PostEffect::GetInstance()->Draw(PostEffectType::kNone, sceneTargets.GetFinalSrv());
			imGuiManager->Draw();
			EngineCommands::BeforePresent();
			graphicsDevice->PostDraw();

			// 描画の上限（設定したときだけ）。垂直同期を切ったときに効きます
			frameTimer->EndFrame();

			if (EngineCommands::QuitRequested()) { break; }
			if (options.smoke && EngineCommands::GetRenderedFrames() >= options.smokeFrames) { break; }
		}

		// --- 後片付けと、起動テスト・自動テストの結果 ---
		EndGame(game);

		// 起動テストの結果。片付けで出た問題も数に入れる
		int exitCode = 0;
		if (options.smoke) {
			const auto problems = GetProblems();
			exitCode = GetProblemCount() == 0 ? 0 : 1;
			nlohmann::json summary = {
				{ "frames", EngineCommands::GetRenderedFrames() },
				{ "problemCount", GetProblemCount() },
				{ "problems", problems },
				{ "passed", exitCode == 0 },
			};
			std::filesystem::create_directories("logs");
			std::ofstream("logs/smoke.json") << summary.dump(2) << "\n";
			Log(std::string("[Smoke] ") + (exitCode == 0 ? "passed" : "FAILED") + " (" + std::to_string(GetProblemCount()) + " problem(s))\n");
		}
		if (testing) {
			exitCode = TestRunner::Report();
		}

		EngineCommands::UnregisterAll();
		RemoteConsole::Stop();
		EwanEngine::Finalize();
		LivePP::Stop();

		return exitCode;
	}
}
