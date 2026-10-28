#include "EcsScene.h"
#include "Registry.h"

namespace EwanEngine {

	EcsScene::EcsScene(std::string scenePath) : scenePath_(std::move(scenePath)) {}

	EcsScene::~EcsScene() {
		ScriptHost::RemoveReloadListener(this);
	}

	void EcsScene::Initialize() {
		RegisterBuiltinEcs();
		ScriptHost::AddReloadListener(this);
		Reload();
	}

	void EcsScene::Finalize() {
		ScriptHost::RemoveReloadListener(this);
	}

	void EcsScene::Reload() {
		SceneSerializer::Load(scenePath_, world_, scene_);
	}

	void EcsScene::OnBeforeScriptReload() {
		// C# の部品とシステムを全部手放す（古いコードを捨てる前に）。状態は JSON に写しておく
		reloadSnapshot_ = SceneSerializer::ToJson(world_, scene_);
		scene_.systems.clear();
		world_.Clear();
	}

	void EcsScene::OnAfterScriptReload() {
		SceneSerializer::FromJson(reloadSnapshot_, world_, scene_);
		reloadSnapshot_ = nlohmann::ordered_json();
	}

	void EcsScene::Update() {
		// 前の描画の GPU の仕事は終わっている（エンジンが PostDraw で待つ）ので、ここなら捨ててよい
		if (reloadRequested_) {
			reloadRequested_ = false;
			Reload();
		}
		editor_.ApplyPending(world_);

		for (auto& system : scene_.systems) {
			system->Update(world_);
		}
		world_.FlushDestroyed();
	}

	void EcsScene::Draw() {
		for (auto& system : scene_.systems) {
			system->Draw(world_);
		}
	}

	void EcsScene::DrawImGui() {
		editor_.DrawImGui(world_, scenePath_.c_str(), scene_.systemNames, {
			.save = [this] { SceneSerializer::Save(scenePath_, world_, scene_); },
			.reload = [this] { reloadRequested_ = true; },
		});
	}
}
