#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "IScene.h"
#include "ISceneTransition.h"

namespace EwanEngine {

	/// <summary>
	/// シーンを積み重ねて回し、切り替える役。ゲームが1つ持ちます。
	/// </summary>
	/// <remarks>
	/// **切り替えは予約です。** `Change` / `Push` / `Pop` はその場では何もせず、
	/// 更新1回が終わった区切りでまとめて行います。処理中のシーンが自分自身を消す事故を防ぐためで、
	/// 同じボタンの押下を次のシーンが拾うこともありません（次のシーンが読むのは次の更新の入力です）。
	///
	/// 外したシーンはすぐには消さず、**次のフレームの頭で消します。**
	/// 更新の中で積んだGPUの命令（パーティクルなど）が、まだ実行されていないためです。
	/// </remarks>
	class SceneManager {
	public:
		using SceneFactory = std::function<std::unique_ptr<IScene>()>;
		using TransitionFactory = std::function<std::unique_ptr<ISceneTransition>()>;

		SceneManager() = default;
		~SceneManager();
		SceneManager(const SceneManager&) = delete;
		SceneManager& operator=(const SceneManager&) = delete;

		// --- 登録・切り替えの予約 ---
		/// <summary>
		/// 名前と作り方を登録します。ImGui の Jump 欄に並び、名前で切り替えられるようになります。
		/// </summary>
		/// <param name="defaultTransition">名前で切り替えたときに使う遷移。無ければ即座に切り替わります</param>
		void Register(const std::string& name, SceneFactory factory, TransitionFactory defaultTransition = nullptr);

		/// <summary>最初のシーン。積んでいるものが無いので、遷移の Out は飛ばして In から始まります</summary>
		void Start(const std::string& name);

		/// <summary>作ったシーンを最初のシーンにします（すぐ入れる）</summary>
		void Start(std::unique_ptr<IScene> first);

		/// <summary>登録した名前へ切り替えます（登録時の遷移を使う）</summary>
		void Change(const std::string& name);

		/// <summary>登録した名前へ、遷移を指定して切り替えます（nullptr なら即座に）</summary>
		void Change(const std::string& name, std::unique_ptr<ISceneTransition> transition);

		/// <summary>作ったシーンへ切り替えます。積んでいるシーンは全部外れます</summary>
		void Change(std::unique_ptr<IScene> next, std::unique_ptr<ISceneTransition> transition = nullptr);

		/// <summary>上に重ねます（ポーズなど）</summary>
		void Push(std::unique_ptr<IScene> overlay);

		/// <summary>一番上を外します</summary>
		void Pop();

		// --- 更新・描画 ---
		/// <summary>更新1回ぶん。最後に、予約された切り替えを行います</summary>
		void Update();

		/// <summary>描画1回ぶん。下から順に描きます（ゲームの絵）</summary>
		void Draw();

		/// <summary>画面の 2D。下から順に描き、遷移の絵を一番上に重ねます（トーンマップの後の画面の絵）</summary>
		void DrawUI();

		// --- エディタ（ImGui） ---
		/// <summary>「Scenes」パネル（積んでいるシーン・遷移・名前で切り替え）と、各シーンの DrawImGui</summary>
		void DrawImGui();

		/// <summary>いちばん上のシーンの DrawGameViewOverlay</summary>
		void DrawGameViewOverlay(float left, float top, float width, float height);
		/// <summary>いちばん上のシーンの DrawGameViewToolbar</summary>
		void DrawGameViewToolbar();
		/// <summary>いちばん上のシーンの DrawMainMenu</summary>
		void DrawMainMenu() { if (!stack_.empty()) { stack_.back()->DrawMainMenu(); } }
		/// <summary>いちばん上のシーンの GameViewOverlayWantsMouse</summary>
		bool GameViewOverlayWantsMouse() const { return !stack_.empty() && stack_.back()->GameViewOverlayWantsMouse(); }
		/// <summary>いちばん上のシーンの RunAfterSaveCheck（シーンが無ければすぐ）</summary>
		void RunAfterSaveCheck(const std::string& what, std::function<void()> action) {
			if (stack_.empty()) { action(); } else { stack_.back()->RunAfterSaveCheck(what, std::move(action)); }
		}

		// --- 状態 ---
		/// <summary>遷移の途中か。メニューの入力を受けないのに使います</summary>
		bool IsTransitioning() const { return transition_ != nullptr; }

		/// <summary>ゲームを終わらせたいと伝える</summary>
		void RequestQuit() { wantsQuit_ = true; }
		/// <summary>終わらせたいと言われたか</summary>
		bool WantsQuit() const { return wantsQuit_; }

		// --- 終了 ---
		/// <summary>
		/// 全部外して、すぐに破棄します（ゲームの終了時）。
		/// </summary>
		/// <remarks>**GPUの完了を待ってから呼んでください。**</remarks>
		void Clear();

	private:
		struct Entry {
			SceneFactory factory;
			TransitionFactory defaultTransition;
		};

		struct Request {
			enum class Kind { Change, Push, Pop } kind = Kind::Change;
			std::unique_ptr<IScene> scene;
			SceneFactory factory;
			std::string name;
			std::unique_ptr<ISceneTransition> transition;
		};

		struct Retired {
			std::unique_ptr<IScene> scene;
			/// <summary>外したときの描画フレーム番号。これより進んでいれば消してよい</summary>
			uint64_t frame = 0;
		};

		// --- 切り替えの実行 ---
		/// <summary>予約した切り替えを、更新の区切りでまとめて行います</summary>
		void ApplyRequests();
		/// <summary>切り替えを始めます（遷移が無ければすぐ入れる）</summary>
		void BeginChange(Request& request);
		/// <summary>遷移を1フレーム進めます</summary>
		void UpdateTransition();

		/// <summary>積んでいるものを全部外して、予約していた次のシーンを入れます</summary>
		void SwapToPending();

		// --- 外したシーンを捨てる ---
		/// <summary>外したシーンを、GPU が使い終わるまで預かります</summary>
		void Retire(std::unique_ptr<IScene> scene);
		/// <summary>GPU が使い終わったシーンを捨てます</summary>
		void CollectRetired();

		// --- 内部の道具 ---
		/// <summary>下から数えて、今回更新／描画する最初の番号</summary>
		size_t FirstUpdated() const;
		size_t FirstDrawn() const;

		std::vector<std::pair<std::string, Entry>> registry_;
		std::vector<std::unique_ptr<IScene>> stack_;
		std::vector<Request> requests_;
		std::vector<Retired> retired_;

		// 遷移中の状態。覆い切るまで次のシーンは作りません（重い読み込みを暗転の後ろに隠すため）
		std::unique_ptr<ISceneTransition> transition_;
		ISceneTransition::Stage stage_ = ISceneTransition::Stage::Out;
		int transitionFrame_ = 0;
		std::unique_ptr<IScene> pendingScene_;
		SceneFactory pendingFactory_;
		std::string pendingName_;

		/// <summary>ImGui に出す、今のシーンの名前（登録名。無ければシーン自身の名前）</summary>
		std::vector<std::string> stackNames_;

		bool wantsQuit_ = false;
	};
}
