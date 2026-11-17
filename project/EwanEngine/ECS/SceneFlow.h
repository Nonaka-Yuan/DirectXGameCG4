#pragma once
#include "PlayMode.h"
#include <memory>
#include <string>
#include <vector>

namespace EwanEngine {

	class IScene;
	class ISceneTransition;
	class SceneManager;

	/// <summary>
	/// ECS のシーンの切り替え役（DataDrivenGame が1つ持つ）。**シーンは名前で呼ぶ**（`SceneCatalog`）。
	/// </summary>
	/// <remarks>
	/// - 切り替えるたびに新しい `EcsScene` を作り、`SceneManager` へ渡す（遷移の演出・GPU が使い終わってからの破棄はそちら）。
	///   暗転（`FadeTransition`）を挟むかは呼ぶ側が決める（C# の `Scene.Load` は挟む）。
	/// - **再生したまま移ると、停止の戻り先（`PlayOrigin`）を次のシーンへ渡す。** 出るシーンが `HandOver`、入るシーンが `TakeContinuingPlay`。
	///   移った先で停止すると `ReturnToOrigin` で再生を始めたシーンを開き直し、`TakeRestore` で再生する前へ戻す。
	/// - 起動するシーン: `-scene` ＞ Debug を手で起動したときは前回最後に開いたシーン ＞ ゲームのフォルダの `game.json` の `startScene` ＞ Desc の既定。
	/// - 最近開いたシーンと前回のシーンは `editor_scenes.json`（ゲームのフォルダ。人ごとの物なので git に入れない）。
	/// - 窓口の `scene.list` / `scene.new` / `scene.startup` / `gamestate.*` はここが載せる（シーンを替えても消えない）。
	/// - C# と窓口から呼べるよう、作っている間は `Active()` で取れる。
	/// </remarks>
	class SceneFlow {
	public:
		/// <param name="fallbackStartPath">game.json が無いときに開くシーン（ゲームのフォルダからの相対パス）</param>
		/// <param name="windowTitle">ウィンドウの題（後ろにシーンの名前を付ける）</param>
		SceneFlow(SceneManager& scenes, std::string fallbackStartPath);
		~SceneFlow();
		SceneFlow(const SceneFlow&) = delete;
		SceneFlow& operator=(const SceneFlow&) = delete;

		/// <summary>今動いている物（無ければ null）</summary>
		static SceneFlow* Active();

		/// <summary>起動するシーンを決めて開く（すぐ入れる）</summary>
		void Start();

		/// <summary>
		/// 名前（かパス）のシーンへ切り替える予約。見つからない・切り替えの途中なら false（理由は error）。
		/// 再生中なら再生したまま移る
		/// </summary>
		bool Open(const std::string& nameOrPath, bool fade, std::string* error = nullptr);

		/// <summary>
		/// 遷移の演出を渡して切り替える予約（GameFlow の出口が暗転の長さ・色を選ぶため）
		/// </summary>
		bool OpenWith(const std::string& nameOrPath, std::unique_ptr<ISceneTransition> transition, std::string* error = nullptr);

		/// <summary>停止の戻り先のシーンを開き直して、再生する前へ戻す（移った先で停止したとき）</summary>
		void ReturnToOrigin(std::unique_ptr<PlayOrigin> origin);

		// ---- EcsScene から ----

		/// <summary>出るシーンが、再生中なら戻り先を渡す（切り替えの途中でなければ捨てる＝ゲームの終わり）</summary>
		void HandOver(std::unique_ptr<PlayOrigin> origin);
		/// <summary>入るシーンが、再生したまま移ってきたなら戻り先を受け取る</summary>
		std::unique_ptr<PlayOrigin> TakeContinuingPlay();
		/// <summary>入るシーンが、停止で戻ってきたなら戻り先を受け取る</summary>
		std::unique_ptr<PlayOrigin> TakeRestore();
		/// <summary>シーンを開いた（最近開いたシーンに足す）</summary>
		void OnSceneOpened(const std::string& path);

		// ---- 一覧・起動シーン・新しいシーン ----

		const std::string& CurrentPath() const { return currentPath_; }
		std::string CurrentName() const;
		/// <summary>最近開いたシーンの名前（新しい順）</summary>
		const std::vector<std::string>& RecentScenes() const { return recent_; }
		/// <summary>game.json の startScene（無ければ空）</summary>
		std::string StartupScene() const;
		/// <summary>game.json の startScene を書き換える（ほかのキーはそのまま）。空なら消す</summary>
		bool SetStartupScene(const std::string& name, std::string* error = nullptr);
		/// <summary>基本の形（エンジンの resources/templates/scene_basic.json）で新しいシーンのファイルを作る。開くのは呼ぶ側</summary>
		bool CreateScene(const std::string& nameWithFolder, std::string* createdPath, std::string* error);

		/// <summary>ゲームのフォルダの直下（ゲームの目印。title と startScene。GameCatalog も読む）</summary>
		static constexpr const char* kGameConfigPath = "game.json";
		static constexpr size_t kMaxRecent = 5;

	private:
		std::unique_ptr<IScene> MakeScene(const std::string& path);
		/// <summary>game.json の startScene。`report` なら書き間違いを問題として報告する（起動したときだけ。メニューは毎フレーム読むので黙る）</summary>
		static std::string ReadStartupScene(bool report);
		void RegisterRemoteCommands();
		void LoadEditorState();
		void SaveEditorState() const;
		/// <summary>最近開いたシーン・前回のシーンを覚えるか（Debug を手で起動したときだけ。自動テストでは人の記録を変えない）</summary>
		bool RemembersScenes() const;

		SceneManager& scenes_;
		std::string fallbackStartPath_;

		std::string currentPath_;
		/// <summary>切り替えを頼んで、次のシーンがまだ入っていない</summary>
		bool changing_ = false;
		std::unique_ptr<PlayOrigin> continuing_;
		std::unique_ptr<PlayOrigin> restore_;

		std::vector<std::string> recent_;
		std::string lastScenePath_;
	};
}
