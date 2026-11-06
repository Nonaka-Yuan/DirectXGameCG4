#include "DataDrivenGame.h"
#include "ECS/Audio/GameAudio.h"
#include "ECS/GameState.h"
#include "ECS/Registry.h"
#include "ECS/SceneFlow.h"
#include "ECS/Effects/EffectEditor.h"
#include "Base/DirectXCommon.h"
#include "Scripting/ScriptFiles.h"
#include "Scripting/ScriptHost.h"
#include "Application.h"
#include "GameCatalog.h"
#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine {

	DataDrivenGame::DataDrivenGame(Desc desc) : desc_(std::move(desc)) {}

	DataDrivenGame::~DataDrivenGame() = default;

	void DataDrivenGame::Initialize() {
		// 登録はシーンを読む前に全部済ませる（C++ のエンジン → ゲームの C++ → ゲームの C#）
		RegisterBuiltinEcs();
		if (desc_.registerGame) { desc_.registerGame(); }
		if (!desc_.scriptAssembly.empty()) {
			// 読めなくても止めない。C# のシステムは JSON の上で「未登録」になり、C++ の分だけで動く
			ScriptHost::LoadGame(desc_.scriptAssembly);
		}

		// 音はシーンをまたぐ（BGM）ので、シーンではなくゲームが持つ
		GameAudio::Initialize();
		GameAudio::RegisterRemoteCommands();
		ScriptFiles::RegisterRemoteCommands();

		// シーンをまたいで残る値は、ゲームを作り直したら空から
		GameState::Clear();
		// 起動するシーンは SceneFlow が決める（-scene ＞ エディタは前回のシーン ＞ game.json の startScene ＞ desc_.startScene）
		flow_ = std::make_unique<SceneFlow>(scenes_, desc_.startScene);
		flow_->Start();
#ifdef USE_IMGUI
		effectEditor_ = std::make_unique<EffectEditor>();
#endif
	}

	void DataDrivenGame::Update() {
		// 更新の頭で。スクリプトの入れ替えは物を捨てるので、シーンが回る前のここでやる
		ScriptHost::Update();
		scenes_.Update();
		GameAudio::Update();
		if (effectEditor_) { effectEditor_->Update(); }
	}

	void DataDrivenGame::Draw() {
		scenes_.Draw();
		if (effectEditor_) {
			// プレビューは自分の描画先へ描くので、終わったらゲームの絵（オフスクリーン）に戻す
			effectEditor_->Draw();
			DirectXCommon::GetInstance()->BindOffscreen();
		}
	}

	void DataDrivenGame::DrawMainMenu() {
		scenes_.DrawMainMenu();
		if (effectEditor_) { effectEditor_->DrawMainMenu(); }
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

	void DataDrivenGame::DrawImGui() {
		scenes_.DrawImGui();
		if (effectEditor_) { effectEditor_->DrawImGui(); }
		ScriptHost::DrawImGui();
		GameAudio::DrawImGui();
#ifdef USE_IMGUI
		DrawNewGamePopup();
		DrawNewScriptPopup();
#endif
	}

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
	void DataDrivenGame::DrawNewScriptPopup() {
		constexpr const char* kPopup = "新しいスクリプト";
		if (openNewScript_) { ImGui::OpenPopup(kPopup); openNewScript_ = false; }
		if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }
		if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
		ImGui::TextUnformatted("scripts/<名前>.cs を作って開きます。保存するとビルドされ、部品として足せるようになります。");
		ImGui::SetNextItemWidth(320.0f);
		const bool enter = ImGui::InputTextWithHint("##ScriptName", "名前（英字で始まる A-Z a-z 0-9 _）", newScriptName_, sizeof(newScriptName_), ImGuiInputTextFlags_EnterReturnsTrue);
		const std::string problem = ScriptFiles::ValidateNewName(newScriptName_);
		if (!problem.empty() && newScriptName_[0] != '\0') { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", problem.c_str()); }
		if (!newScriptError_.empty()) { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", newScriptError_.c_str()); }
		ImGui::BeginDisabled(!problem.empty());
		if (ImGui::Button("作って開く", { 150.0f, 0.0f }) || (enter && problem.empty())) {
			const std::string name = newScriptName_;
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

	void DataDrivenGame::DrawNewGamePopup() {
		constexpr const char* kPopup = "新しいゲーム";
		if (openNewGame_) { ImGui::OpenPopup(kPopup); openNewGame_ = false; }
		if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }
		if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
		ImGui::TextUnformatted("Games/<名前>/ に、光・空・地面・カメラのシーンと C# のひな形を作ります。");
		ImGui::SetNextItemWidth(320.0f);
		const bool enter = ImGui::InputTextWithHint("##GameName", "名前（英字で始まる A-Z a-z 0-9 _）", newGameName_, sizeof(newGameName_), ImGuiInputTextFlags_EnterReturnsTrue);
		const std::string problem = GameCatalog::ValidateNewName(newGameName_);
		if (!problem.empty() && newGameName_[0] != '\0') { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", problem.c_str()); }
		if (!newGameError_.empty()) { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", newGameError_.c_str()); }
		ImGui::BeginDisabled(!problem.empty());
		if (ImGui::Button("作って開く", { 150.0f, 0.0f }) || (enter && problem.empty())) {
			const std::string name = newGameName_;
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

	void DataDrivenGame::Finalize() {
		// シーン（＝C# のシステムの持ち主）を先に消してから、C# を捨てる
		effectEditor_.reset();
		scenes_.Clear();
		flow_.reset();
		GameAudio::Shutdown();
		ScriptHost::UnloadGame();
	}
}
