#include "EcsScene.h"
#include "Prefab.h"
#include "Registry.h"
#include "Systems.h"

namespace EwanEngine {

	EcsScene::EcsScene(std::string scenePath) : scenePath_(std::move(scenePath)) {}

	EcsScene::~EcsScene() {
		ScriptHost::RemoveReloadListener(this);
		UnregisterRemoteCommands();
	}

	void EcsScene::Initialize() {
		RegisterBuiltinEcs();
		ScriptHost::AddReloadListener(this);
		Reload();
		RegisterRemoteCommands();
	}

	void EcsScene::Finalize() {
		ScriptHost::RemoveReloadListener(this);
		UnregisterRemoteCommands();
	}

	void EcsScene::Reload() {
		// プレハブのファイルを直していたら、置いたもの全部に効かせる（覚えた中身を捨てて読み直す）
		Prefab::ClearCache();
		SceneSerializer::Load(scenePath_, world_, scene_);
		// 番号が全部変わるので、元に戻すの履歴は使えない
		editor_.GetHistory().Clear();
	}

	void EcsScene::OpenScene(const std::string& scenePath) {
		// 読み直しと同じく GPU の物を捨てるので、更新の頭まで待つ
		scenePath_ = scenePath;
		reloadRequested_ = true;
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
		// 作り直して番号が変わったので、元に戻すの履歴は使えない
		editor_.GetHistory().Clear();
	}

	void EcsScene::Update() {
		// 読み直しは更新の頭で。GPU の物を持つ描画の分身は RenderSystem が DeferDelete で手放す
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

	RenderSystem* EcsScene::FindRenderSystem() {
		for (auto& system : scene_.systems) {
			if (auto* render = dynamic_cast<RenderSystem*>(system.get())) { return render; }
		}
		return nullptr;
	}

	void EcsScene::DrawGameViewOverlay(float left, float top, float width, float height) {
		editor_.DrawGameViewOverlay(world_, FindRenderSystem(), left, top, width, height);
	}

	void EcsScene::DrawImGui() {
		editor_.DrawImGui(world_, scenePath_.c_str(), scene_.systemNames, {
			.save = [this] { SceneSerializer::Save(scenePath_, world_, scene_); },
			.reload = [this] { reloadRequested_ = true; },
			.open = [this](const std::string& path) { OpenScene(path); },
		});
	}
}
