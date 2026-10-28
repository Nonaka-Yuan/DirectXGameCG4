#include "EcsScene.h"
#include "Registry.h"

namespace EwanEngine {

	EcsScene::EcsScene(std::string scenePath) : scenePath_(std::move(scenePath)) {}

	void EcsScene::Initialize() {
		RegisterBuiltinEcs();
		Reload();
	}

	void EcsScene::Reload() {
		SceneSerializer::Load(scenePath_, world_, scene_);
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
