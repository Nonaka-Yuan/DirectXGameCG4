#include "EcsScene.h"

#include <algorithm>

#include "Audio/GameAudio.h"
#include "GameState.h"
#include "GameFlow.h"
#include "Prefab.h"
#include "Registry.h"
#include "SceneCatalog.h"
#include "SceneSystems.h"
#include "Systems.h"
#include "UI/UISystem.h"
#include "Base/GraphicsDevice.h"
#include "Base/Logger.h"
#include "Framework/EngineContext.h"
#include "Framework/LaunchOptions.h"
#include "Graphics/SceneRenderTargets.h"

namespace EwanEngine {

	//=============================================================================
	// 初期化・終了
	//=============================================================================


	// ===== シーンのファイルを覚えて作る =====
	EcsScene::EcsScene(std::string scenePath) : scenePath_(std::move(scenePath)) {}

	// ===== 壊す（窓口の命令と入れ替えの知らせを外す） =====
	EcsScene::~EcsScene() {
		ScriptHost::RemoveReloadListener(this);
		UnregisterRemoteCommands();
	}

	// ===== 初期化 =====
	void EcsScene::Initialize() {
		// --- 登録とシーンの読み込み ---
#ifdef USE_IMGUI
		const LaunchOptions& options = GetLaunchOptions();
		playOnOpen_ = options.smoke || !options.test.empty();
#endif
		flow_ = SceneFlow::Active();
		editor_.SetPlayMode(&playMode_);
		RegisterBuiltinEcs();
		ScriptHost::AddReloadListener(this);
		GameFlow::OnSceneEntered();
		Reload();

		// --- 再生の受け渡し（停止で戻ってきた・再生したまま移ってきた） ---
		if (flow_) {
			// 停止で戻ってきた → 再生する前へ。再生したまま移ってきた → 再生中から
			if (std::unique_ptr<PlayOrigin> origin = flow_->TakeRestore()) {
				RestoreOrigin(std::move(origin));
			} else if (std::unique_ptr<PlayOrigin> continuing = flow_->TakeContinuingPlay()) {
				playMode_.Continue(std::move(continuing));
			}
			flow_->OnSceneOpened(scenePath_);
		}
		RegisterRemoteCommands();
	}

	// ===== 終了 =====
	void EcsScene::Finalize() {
		// 再生中に出ていくなら、停止の戻り先を次のシーンへ渡す
		if (flow_) { flow_->HandOver(playMode_.HandOver(editor_.GetHistory(), scenePath_, scene_.systemNames)); }
		ScriptHost::RemoveReloadListener(this);
		UnregisterRemoteCommands();
	}

	//=============================================================================
	// 読み込み・保存
	//=============================================================================


	// ===== ファイルから読み直す =====
	void EcsScene::Reload() {
		// プレハブのファイルを直していたら、置いたもの全部に効かせる（覚えた中身を捨てて読み直す）
		Prefab::ClearCache();
		if (SceneSerializer::Load(scenePath_, world_, scene_)) {
			// 手で書いたファイルは黙って直さない（"systems" に書いてある物だけが動く）。足りなければ知らせる
			for (const SceneSystems::Need& need : SceneSystems::FindNeeded(world_)) {
				if (SceneSystems::Has(scene_, need.system)) { continue; }
				ReportProblem("[ECS] " + scenePath_ + ": " + need.entity + " has " + need.component + ", but \"systems\" has no \"" + need.system + "\"\n");
			}
		}

		// --- 時間・履歴・再生を最初に戻す ---
		// 時間（スローの倍率など）も最初から
		world_.Clock() = GameClock{};
		// 番号が全部変わるので、元に戻すの履歴は使えない。ファイルのままなので「変えていない」
		editor_.GetHistory().Clear();
		editor_.GetHistory().MarkSaved();
		syncedHistorySerial_ = editor_.GetHistory().CurrentSerial();
		autoAddedSystems_.clear();
		// 再生の戻り先は前の中身なので捨てる。読み直したら編集中から（再生から始める構成なら、また再生）
		playMode_.Discard(editor_.GetHistory());
		if (playOnOpen_) { playMode_.RequestPlay(); }
	}

	// ===== 再生する前の中身に戻す =====
	void EcsScene::RestoreOrigin(std::unique_ptr<PlayOrigin> origin) {
		// ファイルから読んだ物は捨て、再生を始めたときの写しから同じ番号で作り直す（再生する前の未保存の変更も戻る）
		playMode_.Discard(editor_.GetHistory());
		nlohmann::ordered_json systemsOnly = { { "systems", origin->systemNames }, { "entities", nlohmann::ordered_json::array() } };
		SceneSerializer::FromJson(systemsOnly, world_, scene_);
		for (const EditorHistory::Snapshot& s : origin->entities) { EditorHistory::Restore(world_, s); }
		world_.Clock() = origin->clock;
		GameState::Replace(origin->gameState);
		editor_.GetHistory() = std::move(origin->history);
		editor_.GetHistory().EndPlayMark();
		Log("[ECS] stop (restored " + std::to_string(origin->entities.size()) + " entities of " + scenePath_ + ")\n");
	}

	// ===== 保存 =====
	bool EcsScene::Save() {
		if (playMode_.InPlay()) {
			// 走った後の位置・出た物を焼くと、次に開いたときに壊れている。止めてから保存する
			Log("[ECS] not saved: stop Play first (the scene would be saved as it is while running)\n");
			return false;
		}
		if (!SceneSerializer::Save(scenePath_, world_, scene_)) { return false; }
		editor_.GetHistory().MarkSaved();
		Log("[ECS] saved: " + scenePath_ + "\n");
		return true;
	}

	// ===== 別名で保存 =====
	bool EcsScene::SaveAs(const std::string& nameWithFolder, std::string& error) {
		if (playMode_.InPlay()) {
			error = "stop Play first";
			return false;
		}
		if (error = SceneCatalog::ValidateNewName(nameWithFolder); !error.empty()) { return false; }
		const std::string path = SceneCatalog::PathForNewName(nameWithFolder);
		if (!SceneSerializer::Save(path, world_, scene_)) {
			error = "cannot write " + path;
			return false;
		}
		// 以後はこのファイルを編集する（Unity の Save As と同じ。元のファイルはそのまま）
		scenePath_ = path;
		editor_.GetHistory().MarkSaved();
		if (flow_) { flow_->OnSceneOpened(scenePath_); }
		Log("[ECS] saved as: " + scenePath_ + "\n");
		return true;
	}

	//=============================================================================
	// ほかのシーンを開く
	//=============================================================================


	// ===== 聞かずに開く =====
	bool EcsScene::OpenNow(const std::string& nameOrPath, std::string* error) {
		if (flow_) {
			// 再生中は、ゲームの切り替えと同じく暗転して移る（再生は続く）。編集中は暗転しない
			return flow_->Open(nameOrPath, playMode_.InPlay(), error);
		}
		// 切り替え役が無い（ゲームが自分で EcsScene を持っている）: このシーンの中で読み直す
		const std::optional<std::string> path = SceneCatalog::Resolve(nameOrPath, error);
		if (!path) { return false; }
		scenePath_ = *path;
		reloadRequested_ = true;
		return true;
	}

	// ===== 保存の確認をしてから開く =====
	void EcsScene::RequestOpen(const std::string& nameOrPath) {
		menu_.RequestOpen(MenuContext(), nameOrPath);
	}

	// ===== 停止で再生を始めたシーンへ戻る =====
	bool EcsScene::StopToOtherSceneIfRequested() {
		if (!flow_ || !playMode_.WantsStopToOtherScene()) { return false; }
		GameAudio::StopAll();
		flow_->ReturnToOrigin(playMode_.TakeOtherSceneOrigin());
		return true;
	}

	//=============================================================================
	// スクリプトの入れ替え
	//=============================================================================


	// ===== 入れ替えの前（状態を写して全部手放す） =====
	void EcsScene::OnBeforeScriptReload() {
		// C# の部品とシステムを全部手放す（古いコードを捨てる前に）。状態は JSON に写しておく
		reloadSnapshot_ = SceneSerializer::ToJson(world_, scene_);
		scene_.systems.clear();
		world_.Clear();
	}

	// ===== 入れ替えの後（写しから作り直す） =====
	void EcsScene::OnAfterScriptReload() {
		SceneSerializer::FromJson(reloadSnapshot_, world_, scene_);
		reloadSnapshot_ = nlohmann::ordered_json();
		// 作り直して番号が変わったので、元に戻すの履歴は使えない
		editor_.GetHistory().Clear();
	}

	//=============================================================================
	// 更新
	//=============================================================================


	// ===== 更新 =====
	void EcsScene::Update() {
		// --- 予約した読み直し・編集・再生と停止を当てる ---
		// 読み直しは更新の頭で。GPU の物を持つ描画の分身は RenderSystem が DeferDelete で手放す
		if (reloadRequested_) {
			reloadRequested_ = false;
			Reload();
		}
		editor_.ApplyPending(world_);
		// 移ってきたシーンで停止したら、再生を始めたシーンを開き直す（このシーンは更新の区切りで外れる）
		StopToOtherSceneIfRequested();
		playMode_.ApplyPending(world_, editor_.GetHistory());

		// --- システムを回す ---
		// 止めている間は、ゲームを進めないシステム（行列・カメラ・描画の準備・UI）だけ回す
		const bool simulating = playMode_.ConsumeSimulationStep();
		world_.SetSimulating(simulating);
		world_.Clock().BeginTick(simulating);
		for (auto& system : scene_.systems) {
			if (simulating || system->RunsWhileStopped()) { system->Update(world_); }
		}

		// --- 消す予約を実行して、システムを部品に合わせる ---
		world_.FlushDestroyed();
		// 消す予約を実行した後に見る（作った物を元に戻すと、更新の終わりまで残っているため）
		SyncSystemsWithComponents();
	}

	// ===== システムを部品に合わせる =====
	void EcsScene::SyncSystemsWithComponents() {
		// エディタの変更は全部履歴に載る（Inspector・ドラッグ・プレハブ・窓口）ので、履歴が動いたときだけ見る
		const uint64_t serial = editor_.GetHistory().CurrentSerial();
		if (serial == syncedHistorySerial_) { return; }
		syncedHistorySerial_ = serial;

		const std::vector<SceneSystems::Need> needs = SceneSystems::FindNeeded(world_);
		for (const SceneSystems::Need& need : needs) {
			if (SceneSystems::Has(scene_, need.system)) { continue; }
			SceneSystems::Insert(scene_, need.system);
			autoAddedSystems_.push_back(need.system);
			Log("[ECS] added system " + need.system + " (" + need.entity + " has " + need.component + ")\n");
		}
		// 元に戻すなどで使う部品が無くなったら、自動で足した物だけ外す
		// std::erase_if: ラムダが true を返した要素を取り除く（外したシステムを一覧からも消す）
		std::erase_if(autoAddedSystems_, [&](const std::string& system) {
			const bool used = std::any_of(needs.begin(), needs.end(), [&](const SceneSystems::Need& need) { return need.system == system; });
			if (used) { return false; }
			SceneSystems::Remove(scene_, system);
			Log("[ECS] removed system " + system + " (nothing uses it now)\n");
			return true;
		});
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 描画 =====
	void EcsScene::Draw() {
		for (auto& system : scene_.systems) {
			system->Draw(world_);
		}
		// エディタの UI パネルの絵（UI だけを自分の描き先へ）。描き先が変わるので、ゲームの絵へ戻す
		UISystem* ui = nullptr;
		for (auto& system : scene_.systems) {
			if (auto* found = dynamic_cast<UISystem*>(system.get())) { ui = found; break; }
		}
		if (editor_.RenderUIPreview(world_, ui)) { EngineContext::Get().SceneTargets().BindScene(); }
	}

	// ===== 画面の 2D を描く =====
	void EcsScene::DrawUI() {
		for (auto& system : scene_.systems) {
			system->DrawUI(world_);
		}
	}

	// ===== Render のシステムを探す =====
	RenderSystem* EcsScene::FindRenderSystem() {
		for (auto& system : scene_.systems) {
			if (auto* render = dynamic_cast<RenderSystem*>(system.get())) { return render; }
		}
		return nullptr;
	}

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== ゲームの画面の上の帯 =====
	void EcsScene::DrawGameViewToolbar() {
		editor_.DrawGameViewToolbar(world_,FindRenderSystem());
	}

	// ===== ゲームの画面に重ねる物（ギズモなど） =====
	void EcsScene::DrawGameViewOverlay(float left, float top, float width, float height) {
		editor_.DrawGameViewOverlay(world_, FindRenderSystem(), left, top, width, height);
	}

	// ===== シーンのメニューに渡す操作 =====
	SceneMenu::Context EcsScene::MenuContext() {
		SceneMenu::Context context;
		context.currentPath = scenePath_;
		context.dirty = editor_.GetHistory().IsDirty();
		context.inPlay = playMode_.InPlay();
		context.flow = flow_;
		context.save = [this] { return Save(); };
		context.reload = [this] { reloadRequested_ = true; };
		context.open = [this](const std::string& nameOrPath, std::string& error) { return OpenNow(nameOrPath, &error); };
		context.createAndOpen = [this](const std::string& name, std::string& error) {
			std::string path;
			if (!flow_) {
				error = "no scene flow";
				return false;
			}
			return flow_->CreateScene(name, &path, &error) && OpenNow(path, &error);
		};
		context.saveAs = [this](const std::string& name, std::string& error) { return SaveAs(name, error); };
		return context;
	}

	// ===== 保存の確認をしてから行う =====
	void EcsScene::RunAfterSaveCheck(const std::string& what, std::function<void()> action) {
		menu_.RunAfterSaveCheck(MenuContext(), what, std::move(action));
	}

	// ===== メニューバー =====
	void EcsScene::DrawMainMenu() {
		menu_.DrawMainMenu(MenuContext());
	}

	// ===== エディタのパネル =====
	void EcsScene::DrawImGui() {
		editor_.DrawImGui(world_, scenePath_.c_str(), scene_.systemNames, {
			.save = [this] { Save(); },
			.reload = [this] { reloadRequested_ = true; },
			.open = [this](const std::string& path) { RequestOpen(path); },
		});
#ifdef USE_IMGUI
		menu_.DrawPopups(MenuContext());
#endif
	}
}
