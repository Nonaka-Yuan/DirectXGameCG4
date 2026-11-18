#pragma once
#include <functional>
#include <string>

namespace EwanEngine {

	class SceneManager;

	/// <summary>
	/// 画面1つぶん（タイトル・戦闘・ポーズなど）。`SceneManager` が積み重ねて回します。
	/// </summary>
	/// <remarks>
	/// 作り直すと重いもの（読み込みに時間がかかる戦場など）はシーンに持たせず、
	/// ゲーム側の共有の置き場所に置いて、コンストラクタで参照を受け取ってください。
	/// シーン自体は入るたびに作られ、出るたびに捨てられます。
	/// </remarks>
	class IScene {
	public:
		virtual ~IScene() = default;

		// --- 入る・出る ---
		/// <summary>入ったとき。前のシーンはもう外されています（遷移があれば覆い切った後）</summary>
		virtual void Initialize() {}

		/// <summary>出るとき。この後、GPUが使い終わるのを待ってから破棄されます</summary>
		virtual void Finalize() {}

		// --- 更新・描画 ---
		/// <summary>固定の刻み（kFixedDeltaTime 秒）の更新1回ぶん</summary>
		virtual void Update() = 0;

		/// <summary>描画1回ぶん</summary>
		virtual void Draw() = 0;

		/// <summary>画面の 2D（IGame の同名を見てください）</summary>
		virtual void DrawUI() {}

		// --- エディタ（ImGui） ---
		/// <summary>ImGui の窓（IGame の同名を見てください）</summary>
		virtual void DrawImGui() {}

		/// <summary>画面の上のメニューバーの中身（いちばん上のシーンだけ呼ばれる。IGame の同名を見てください）</summary>
		virtual void DrawMainMenu() {}

		/// <summary>保存していない変更があれば聞いてから `action`（ゲームの切り替えなど、シーンを捨てる前に呼ぶ）。`what` は確認の窓に出す「何をするか」</summary>
		virtual void RunAfterSaveCheck(const std::string& what, std::function<void()> action) { (void)what; action(); }

		/// <summary>エディタの「Game」パネルの絵の上に重ねて描く（いちばん上のシーンだけ呼ばれる。IGame の同名を見てください）</summary>
		virtual void DrawGameViewOverlay(float left, float top, float width, float height) { (void)left; (void)top; (void)width; (void)height; }
		/// <summary>IGame の同名を見てください（いちばん上のシーンだけ呼ばれる）</summary>
		virtual void DrawGameViewToolbar() {}
		/// <summary>IGame の同名を見てください</summary>
		virtual bool GameViewOverlayWantsMouse() const { return false; }

		// --- 積み重ね ---
		/// <summary>上に別のシーンが積まれたとき（例：ポーズで音を下げる）</summary>
		virtual void OnCovered() {}

		/// <summary>上のシーンが外れて、また一番上になったとき</summary>
		virtual void OnUncovered() {}

		/// <summary>自分が上に積まれているとき、下のシーンも更新するか</summary>
		virtual bool UpdatesBelow() const { return false; }

		/// <summary>自分が上に積まれているとき、下のシーンも描くか</summary>
		virtual bool DrawsBelow() const { return false; }

		// --- 名前 ---
		/// <summary>ImGui に出す名前（Scenes パネル）</summary>
		virtual const char* GetDebugName() const { return "Scene"; }

	protected:
		/// <summary>切り替えの予約はここから。**実際に切り替わるのは更新の区切り**です</summary>
		SceneManager& Scenes() const { return *manager_; }

		/// <summary>このシーンに入ってからの更新回数。入った最初の Update で 1</summary>
		int GetFrame() const { return frame_; }

	private:
		friend class SceneManager;
		SceneManager* manager_ = nullptr;
		int frame_ = 0;
	};
}
