#pragma once
#include <string>

#include "Scene/IScene.h"
#include "Scripting/ScriptHost.h"
#include "PlayMode.h"
#include "SceneEditor.h"
#include "SceneFlow.h"
#include "SceneMenu.h"
#include "SceneSerializer.h"
#include "World.h"

namespace EwanEngine {

	/// <summary>
	/// シーンの JSON 1つを読んで回す画面。**中身（もの・部品・システムの順番）は全部 JSON が決めます。**
	/// </summary>
	/// <remarks>
	/// 1回の更新: 予約した編集を当てる → 予約した再生・停止 → JSON の順にシステムの Update → 消す予約を実行。
	/// エディタで止めている間（Debug の起動直後・停止・一時停止）は `RunsWhileStopped` のシステムだけ回す（`PlayMode`）。
	/// 描画: JSON の順にシステムの Draw。
	///
	/// スクリプトの入れ替えのときは、今の状態を JSON に写して全部手放し、新しいコードで作り直します
	/// （インスペクタで変えた値や位置は残る。C# の保存されないフィールドは消える）。
	///
	/// **別のシーンへ移るときは、このシーンごと作り直す**（`SceneFlow` が新しい EcsScene を作る）。
	/// 再生中に移ると、停止の戻り先を次のシーンへ渡す（Finalize で `SceneFlow::HandOver`、Initialize で受け取る）。
	/// </remarks>
	class EcsScene : public IScene, public IScriptReloadListener {
	public:
		/// <param name="scenePath">ゲームのフォルダからの相対パス（例: "resources/scenes/main.json"）</param>
		explicit EcsScene(std::string scenePath);
		~EcsScene() override;

		// --- 初期化・終了 ---
		void Initialize() override;
		void Finalize() override;

		// --- 更新・描画 ---
		void Update() override;
		void Draw() override;
		void DrawUI() override;

		// --- エディタ（ImGui） ---
		void DrawImGui() override;
		void DrawMainMenu() override;
		void RunAfterSaveCheck(const std::string& what, std::function<void()> action) override;
		void DrawGameViewOverlay(float left, float top, float width, float height) override;
		void DrawGameViewToolbar() override;
		bool GameViewOverlayWantsMouse() const override { return editor_.GizmoWantsMouse(); }
		const char* GetDebugName() const override { return "EcsScene"; }

		// --- スクリプトの入れ替え ---
		void OnBeforeScriptReload() override;
		void OnAfterScriptReload() override;

		// --- 中身・ほかのシーンを開く ---
		World& GetWorld() { return world_; }

		/// <summary>
		/// 別のシーン（名前かパス）を開く。編集中で保存していない変更があれば、先に「保存する？」を聞く（エディタの操作から）。
		/// 再生中なら再生したまま移る
		/// </summary>
		void RequestOpen(const std::string& nameOrPath);

	private:
		// --- 読み込み・保存・開く ---
		/// <summary>ファイルから読み直す（時間・履歴・再生も最初から）</summary>
		void Reload();
		/// <summary>保存（再生中は保存しない。保存したら true）</summary>
		bool Save();
		/// <summary>別名で保存して、以後はそのファイルを編集する（Unity の Save As）</summary>
		bool SaveAs(const std::string& nameWithFolder, std::string& error);
		/// <summary>聞かずに開く（再生中なら暗転して移る）。開けなければ false</summary>
		bool OpenNow(const std::string& nameOrPath, std::string* error = nullptr);
		/// <summary>停止を頼まれていて戻り先が別のシーンなら、そちらを開き直す</summary>
		bool StopToOtherSceneIfRequested();
		/// <summary>停止で戻ってきた: ファイルを読んだ上に、再生する前の World・時間・GameState・履歴を戻す</summary>
		void RestoreOrigin(std::unique_ptr<PlayOrigin> origin);

		// --- 内部の道具 ---
		/// <summary>シーンのメニューに渡す操作（保存・開く・作る）</summary>
		SceneMenu::Context MenuContext();
		/// <summary>エディタで部品が変わったら、足りないシステムを足し、自動で足した物で要らなくなった物を外す（システムを回し終えて、消す予約を実行した後で）</summary>
		void SyncSystemsWithComponents();

		/// <summary>シーンの "systems" の中の Render（エディタのクリックで選ぶのに使う）。無ければ nullptr</summary>
		class RenderSystem* FindRenderSystem();

		// --- 窓口の命令 ---
		/// <summary>外からの操作の窓口に scene.* / entity.* / input.* を載せる（EcsSceneCommands.cpp）</summary>
		void RegisterRemoteCommands();
		void UnregisterRemoteCommands();

		// --- 持っている値 ---
		std::string scenePath_;
		World world_;
		SceneSerializer::Scene scene_;
		SceneEditor editor_;
		SceneMenu menu_;
		PlayMode playMode_;
		/// <summary>切り替え役（DataDrivenGame が持つ。無ければ、開くのはこのシーンの中で読み直す）</summary>
		SceneFlow* flow_ = nullptr;
		/// <summary>窓口の命令を載せているか（外したシーンが後で壊れるとき、次のシーンが載せた同じ名前を外さないように）</summary>
		bool commandsRegistered_ = false;
		/// <summary>
		/// 開いたら再生から始めるか。エディタのある Debug で手で起動したときだけ false（編集してから再生する。Unity と同じ）。
		/// エディタの無い構成・自動テスト・起動テストは true（ゲームが動いていないと確かめられない）
		/// </summary>
		bool playOnOpen_ = true;
		/// <summary>読み直しも GPU の物を捨てるので、更新の頭まで待つ</summary>
		bool reloadRequested_ = false;
		/// <summary>システムを合わせたときの履歴の手順。変わったら合わせ直す</summary>
		uint64_t syncedHistorySerial_ = 0;
		/// <summary>SyncSystemsWithComponents が足したシステム（戻して要らなくなったら外す。手で書いた物は外さない）</summary>
		std::vector<std::string> autoAddedSystems_;
		/// <summary>スクリプトの入れ替えの間だけ持つ、今の状態の写し</summary>
		nlohmann::ordered_json reloadSnapshot_;
	};
}
