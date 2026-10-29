#include "DataDrivenGame.h"
#include "ECS/EcsScene.h"
#include "ECS/Registry.h"
#include "Scripting/ScriptHost.h"
#include "Framework/LaunchOptions.h"

namespace EwanEngine {

	void DataDrivenGame::Initialize() {
		// 登録はシーンを読む前に全部済ませる（C++ のエンジン → ゲームの C++ → ゲームの C#）
		RegisterBuiltinEcs();
		if (desc_.registerGame) { desc_.registerGame(); }
		if (!desc_.scriptAssembly.empty()) {
			// 読めなくても止めない。C# のシステムは JSON の上で「未登録」になり、C++ の分だけで動く
			ScriptHost::LoadGame(desc_.scriptAssembly);
		}

		// 起動の引数 -scene があればそちら（起動テストで別のシーンを試すため）
		const std::string& overrideScene = GetLaunchOptions().scene;
		const std::string path = overrideScene.empty() ? desc_.startScene : overrideScene;
		scenes_.Register("start", [path] { return std::make_unique<EcsScene>(path); });
		scenes_.Start("start");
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
		ScriptHost::UnloadGame();
	}
}
