#include "DataDrivenGame.h"

#include "ECS/Audio/GameAudio.h"
#include "ECS/GameState.h"
#include "ECS/Registry.h"
#include "ECS/SceneFlow.h"
#include "ECS/Effects/EffectEditor.h"
#include "ECS/GameFlowEditor.h"
#include "ECS/EditorView.h"
#include "ECS/SceneMenu.h"
#include "ECS/Collision/ColliderGizmo.h"
#include "ECS/Input/InputMapLibrary.h"
#include "ECS/Input/InputMapEditor.h"
#include "Debug/CommandPalette.h"
#include "Framework/EngineContext.h"
#include "Graphics/SceneRenderTargets.h"
#include "Scripting/ScriptFiles.h"
#include "Scripting/ScriptHost.h"
#include "Application.h"
#include "GameCatalog.h"
#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine {

	//=============================================================================
	// 作る・初期化
	//=============================================================================


	// ===== 作る =====
	DataDrivenGame::DataDrivenGame(Desc desc) : desc_(std::move(desc)) {}

	// ===== 壊す =====
	DataDrivenGame::~DataDrivenGame() = default;

	// ===== 登録してから最初のシーンを開く =====
	void DataDrivenGame::Initialize() {
		// --- 部品・システムと C# の登録 ---
		// 登録はシーンを読む前に全部済ませる（C++ のエンジン → ゲームの C++ → ゲームの C#）
		RegisterBuiltinEcs();
		if (desc_.registerGame) { desc_.registerGame(); }
		if (!desc_.scriptAssembly.empty()) {
			// 読めなくても止めない。C# のシステムは JSON の上で「未登録」になり、C++ の分だけで動く
			ScriptHost::LoadGame(desc_.scriptAssembly);
		}

		// --- シーンをまたぐ物と、最初のシーン ---
		// 音はシーンをまたぐ（BGM）ので、シーンではなくゲームが持つ
		GameAudio::Initialize();
		GameAudio::RegisterRemoteCommands();
		ScriptFiles::RegisterRemoteCommands();
		InputMapLibrary::RegisterRemoteCommands();

		// シーンをまたいで残る値は、ゲームを作り直したら空から
		GameState::Clear();
		// 起動するシーンは SceneFlow が決める（-scene ＞ エディタは前回のシーン ＞ game.json の startScene ＞ desc_.startScene）
		flow_ = std::make_unique<SceneFlow>(scenes_, desc_.startScene);
		flow_->Start();
#ifdef USE_IMGUI
		effectEditor_ = std::make_unique<EffectEditor>();
		flowEditor_ = std::make_unique<GameFlowEditor>();
		inputEditor_ = std::make_unique<InputMapEditor>();
#endif
		RegisterPaletteCommands();
	}

	// ===== コマンドパレットの命令を足す =====
	void DataDrivenGame::RegisterPaletteCommands() {
		using CommandPalette::Command;
		using CommandPalette::Remote;
		// 保存の確認が要る物は、メニューと同じ窓を開く（窓口の scene.new などは確認せずに捨てるため）
		auto sceneMenu = [](SceneMenu::Request request) { return [request] { SceneMenu::RequestFromOutside(request); }; };
		auto playState = [] {
			const std::optional<nlohmann::json> state = CommandPalette::Call("play.state");
			return state && state->is_object() ? state->value("state", std::string()) : std::string();
		};
		// std::to_array は {...} の並びから std::array を作る（要素の数を数えて書かなくてよい）
		const auto commands = std::to_array<Command>({
			{ .id = "file.new_scene", .label = "新しいシーン...", .category = "ファイル", .shortcut = "Ctrl+N", .run = sceneMenu(SceneMenu::Request::NewScene) },
			{ .id = "file.open_scene", .label = "シーンを開く...", .category = "ファイル", .shortcut = "Ctrl+O", .run = sceneMenu(SceneMenu::Request::OpenScene) },
			{ .id = "file.save", .label = "シーンを保存", .category = "ファイル", .shortcut = "Ctrl+S", .run = sceneMenu(SceneMenu::Request::Save) },
			{ .id = "file.save_as", .label = "シーンを別名で保存...", .category = "ファイル", .shortcut = "Ctrl+Shift+S", .run = sceneMenu(SceneMenu::Request::SaveAs) },
			{ .id = "file.reload", .label = "シーンを読み直す（変更を捨てる）", .category = "ファイル", .run = Remote("scene.reload") },
			{ .id = "file.new_script", .label = "新しいスクリプト...", .category = "ファイル",
				.run = [this] { newScriptName_[0] = '\0'; newScriptError_.clear(); openNewScript_ = true; } },
			{ .id = "file.new_game", .label = "新しいゲーム...", .category = "ファイル",
				.run = [this] { newGameName_[0] = '\0'; newGameError_.clear(); openNewGame_ = true; } },
			{ .id = "play.toggle", .label = "再生 / 停止", .category = "再生", .shortcut = "Ctrl+P",
				.run = [playState] { CommandPalette::Call(playState() == "editing" ? "play.start" : "play.stop"); } },
			{ .id = "play.pause", .label = "一時停止 / 続ける", .category = "再生", .shortcut = "Ctrl+Shift+Space",
				.run = [playState] { CommandPalette::Call(playState() == "paused" ? "play.start" : "play.pause"); } },
			{ .id = "play.step", .label = "コマ送り（一時停止中）", .category = "再生", .shortcut = "Ctrl+Alt+P", .run = Remote("play.step") },
			{ .id = "edit.undo", .label = "元に戻す", .category = "編集", .shortcut = "Ctrl+Z", .run = Remote("editor.undo") },
			{ .id = "edit.redo", .label = "やり直す", .category = "編集", .shortcut = "Ctrl+Y", .run = Remote("editor.redo") },
			{ .id = "view.toggle", .label = "Game / Debug ビューを切り替える", .category = "表示", .shortcut = "Tab",
				.run = [] { EditorView::SetMode(EditorView::IsDebug() ? EditorView::Mode::Game : EditorView::Mode::Debug); } },
			{ .id = "view.colliders", .label = "当たり判定を全部見せる / 隠す", .category = "表示",
				.run = [] { ColliderGizmoSystem::visible = !ColliderGizmoSystem::visible; } },
			{ .id = "effect.editor", .label = "エフェクトエディタを出す", .category = "エフェクト", .run = Remote("effecteditor.show", { { "visible", true } }) },
			{ .id = "game.flow_editor", .label = "Game Flow Editor を出す", .category = "ゲーム", .run = Remote("flow.editor", { { "visible", true } }) },
			{.id = "game.input_editor", .label = "Input Map Editor を出す（キーとパッドの割り当て）", .category = "ゲーム", .run = Remote("inputmap.editor", { { "visible", true } }) },
			// UI のひな形（画面の真ん中に作る。パネルの子に作るなら Hierarchy の「+ UI」）
			{ .id = "ui.create.panel", .label = "UI: パネルを作る", .category = "UI", .run = Remote("ui.create", { { "kind", "panel" } }) },
			{ .id = "ui.create.image", .label = "UI: 絵を作る", .category = "UI", .run = Remote("ui.create", { { "kind", "image" } }) },
			{ .id = "ui.create.text", .label = "UI: 文字を作る", .category = "UI", .run = Remote("ui.create", { { "kind", "text" } }) },
			{ .id = "ui.create.button", .label = "UI: ボタンを作る", .category = "UI", .run = Remote("ui.create", { { "kind", "button" } }) },
			{ .id = "ui.create.gauge", .label = "UI: ゲージを作る", .category = "UI", .run = Remote("ui.create", { { "kind", "gauge" } }) },
		});
		for (const Command& command : commands) { CommandPalette::Register(this, command); }
	}

	//=============================================================================
	// 更新・描画
	//=============================================================================


	// ===== 更新 =====
	void DataDrivenGame::Update() {
		// 更新の頭で。スクリプトの入れ替えは物を捨てるので、シーンが回る前のここでやる
		ScriptHost::Update();
		// 割り当ての表の書き換えを見る（止めている間も。シーンのシステムに置くと、止めている間は回らない）
		InputMapLibrary::Poll();
		scenes_.Update();
		GameAudio::Update();
		if (effectEditor_) { effectEditor_->Update(); }
	}

	// ===== 描画 =====
	void DataDrivenGame::Draw() {
		scenes_.Draw();
		if (effectEditor_) {
			// プレビューは自分の描画先へ描くので、終わったらゲームの絵（オフスクリーン）に戻す
			effectEditor_->Draw();
			EngineContext::Get().SceneTargets().BindScene();
		}
	}

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== メニューバー =====
	void DataDrivenGame::DrawMainMenu() {
		scenes_.DrawMainMenu();
		// メニューバーは呼んだ順に並ぶ。File・Scene の隣に Game
		if (flowEditor_) { flowEditor_->DrawMainMenu(); }
		if (effectEditor_) { effectEditor_->DrawMainMenu(); }
		if (inputEditor_) { inputEditor_->DrawMainMenu(); }
#ifdef USE_IMGUI
		// 同じ名前の BeginMenu は ImGui がまとめるので、シーンの File の下に続けて出る
		if (ImGui::BeginMenu("File")) {
			ImGui::Separator();
			if (ImGui::MenuItem("新しいスクリプト...")) {
				newScriptName_[0] = '\0';
				newScriptError_.clear();
				openNewScript_ = true;
			}
			ImGui::Separator();
			if (ImGui::MenuItem("新しいゲーム...")) {
				newGameName_[0] = '\0';
				newGameError_.clear();
				openNewGame_ = true;
			}
			if (ImGui::BeginMenu("ゲームを開く")) {
				const std::string current = GameCatalog::Selected();
				for (const GameCatalog::Entry& entry : GameCatalog::List()) {
					const std::string label = entry.title == entry.name ? entry.name : entry.title + " (" + entry.name + ")";
					if (ImGui::MenuItem(label.c_str(), nullptr, entry.name == current) && entry.name != current) {
						SwitchGame(entry.name);
					}
				}
				ImGui::EndMenu();
			}
			ImGui::EndMenu();
		}
#endif
	}

	// ===== パネルを出す =====
	void DataDrivenGame::DrawImGui() {
		scenes_.DrawImGui();
		if (effectEditor_) { effectEditor_->DrawImGui(); }
		if (flowEditor_) { flowEditor_->DrawImGui(); }
		if (inputEditor_) { inputEditor_->DrawImGui(); }
		ScriptHost::DrawImGui();
		GameAudio::DrawImGui();
#ifdef USE_IMGUI
		DrawNewGamePopup();
		DrawNewScriptPopup();
#endif
	}

	// ===== 別のゲームを開く =====
	void DataDrivenGame::SwitchGame(const std::string& name) {
		// エフェクトエディタ → シーンの順に保存の確認をしてから、選んで作り直す（作り直すのは Application が更新の頭で）
		auto afterScene = [this, name] {
			scenes_.RunAfterSaveCheck(name + " を開く", [name] {
				if (GameCatalog::Select(name)) { RequestRestartGame(); }
			});
		};
		if (effectEditor_) { effectEditor_->RunAfterSaveCheck(afterScene); } else { afterScene(); }
	}

#ifdef USE_IMGUI
	// ===== 新しいスクリプトの窓 =====
	void DataDrivenGame::DrawNewScriptPopup() {
		constexpr const char* kPopup = "新しいスクリプト";
		if (openNewScript_) { ImGui::OpenPopup(kPopup); openNewScript_ = false; }
		if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }
		if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
		ImGui::TextUnformatted("scripts/<名前>.cs を作って開きます。保存するとビルドされ、部品として足せるようになります。");
		ImGui::SetNextItemWidth(320.0f);
		const bool enter = ImGui::InputTextWithHint("##ScriptName", "名前（英字で始まる A-Z a-z 0-9 _）", newScriptName_.data(), newScriptName_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
		const std::string problem = ScriptFiles::ValidateNewName(newScriptName_.data());
		if (!problem.empty() && newScriptName_[0] != '\0') { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", problem.c_str()); }
		if (!newScriptError_.empty()) { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", newScriptError_.c_str()); }
		ImGui::BeginDisabled(!problem.empty());
		if (ImGui::Button("作って開く", { 150.0f, 0.0f }) || (enter && problem.empty())) {
			const std::string name = newScriptName_.data();
			if (ScriptFiles::Create(name, &newScriptError_)) {
				ScriptFiles::Open(name);
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("やめる", { 150.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
		ImGui::EndPopup();
	}

	// ===== 新しいゲームの窓 =====
	void DataDrivenGame::DrawNewGamePopup() {
		constexpr const char* kPopup = "新しいゲーム";
		if (openNewGame_) { ImGui::OpenPopup(kPopup); openNewGame_ = false; }
		if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }
		if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
		ImGui::TextUnformatted("Games/<名前>/ に、光・空・地面・カメラのシーンと C# のひな形を作ります。");
		ImGui::SetNextItemWidth(320.0f);
		const bool enter = ImGui::InputTextWithHint("##GameName", "名前（英字で始まる A-Z a-z 0-9 _）", newGameName_.data(), newGameName_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
		const std::string problem = GameCatalog::ValidateNewName(newGameName_.data());
		if (!problem.empty() && newGameName_[0] != '\0') { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", problem.c_str()); }
		if (!newGameError_.empty()) { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", newGameError_.c_str()); }
		ImGui::BeginDisabled(!problem.empty());
		if (ImGui::Button("作って開く", { 150.0f, 0.0f }) || (enter && problem.empty())) {
			const std::string name = newGameName_.data();
			if (GameCatalog::Create(name, &newGameError_)) {
				ImGui::CloseCurrentPopup();
				SwitchGame(name);
			}
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("やめる", { 150.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
		ImGui::EndPopup();
	}
#endif

	//=============================================================================
	// 終了
	//=============================================================================


	// ===== 片付ける =====
	void DataDrivenGame::Finalize() {
		CommandPalette::UnregisterOwner(this);
		// シーン（＝C# のシステムの持ち主）を先に消してから、C# を捨てる
		inputEditor_.reset();
		flowEditor_.reset();
		effectEditor_.reset();
		scenes_.Clear();
		flow_.reset();
		// パスはゲームのフォルダからなので、別のゲームを開く前に忘れる
		InputMapLibrary::Clear();
		GameAudio::Shutdown();
		ScriptHost::UnloadGame();
	}
}
