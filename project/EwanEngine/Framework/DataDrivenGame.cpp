#include "DataDrivenGame.h"
#include "ECS/GameState.h"
#include "ECS/Registry.h"
#include "ECS/SceneFlow.h"
#include "ECS/Effects/EffectEditor.h"
#include "Base/DirectXCommon.h"
#include "Scripting/ScriptHost.h"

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
	}

	void DataDrivenGame::DrawImGui() {
		scenes_.DrawImGui();
		if (effectEditor_) { effectEditor_->DrawImGui(); }
		ScriptHost::DrawImGui();
	}

	void DataDrivenGame::Finalize() {
		// シーン（＝C# のシステムの持ち主）を先に消してから、C# を捨てる
		effectEditor_.reset();
		scenes_.Clear();
		flow_.reset();
		ScriptHost::UnloadGame();
	}
}
