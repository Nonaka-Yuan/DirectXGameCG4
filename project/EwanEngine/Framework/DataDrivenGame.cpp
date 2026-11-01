#include "DataDrivenGame.h"
#include "ECS/GameState.h"
#include "ECS/Registry.h"
#include "ECS/SceneFlow.h"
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
		flow_ = std::make_unique<SceneFlow>(scenes_, desc_.startScene, desc_.title);
		flow_->Start();
	}

	void DataDrivenGame::Update() {
		// 更新の頭で。スクリプトの入れ替えは物を捨てるので、シーンが回る前のここでやる
		ScriptHost::Update();
		scenes_.Update();
	}

	void DataDrivenGame::DrawImGui() {
		scenes_.DrawImGui();
		ScriptHost::DrawImGui();
	}

	void DataDrivenGame::Finalize() {
		// シーン（＝C# のシステムの持ち主）を先に消してから、C# を捨てる
		scenes_.Clear();
		flow_.reset();
		ScriptHost::UnloadGame();
	}
}
