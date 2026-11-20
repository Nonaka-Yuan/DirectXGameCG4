#pragma once
#include <array>
#include <functional>
#include <memory>
#include <string>

#include "IGame.h"
#include "Scene/SceneManager.h"

namespace EwanEngine {

	class SceneFlow;
	class EffectEditor;
	class GameFlowEditor;
	class InputMapEditor;

	/// <summary>
	/// 最初のシーンの JSON を開くだけのゲーム。**ゲーム側にコードを書かずに始めるための入口**です。
	/// </summary>
	/// <remarks>
	/// ゲーム固有のコンポーネントやシステムがあるときは `registerGame` で登録します
	/// （エンジンの分を登録した後、シーンを読む前に呼ばれます）。
	/// </remarks>
	class DataDrivenGame : public IGame {
	public:
		struct Desc {
			std::wstring title;
			/// <summary>`<これ>/resources` を持つフォルダの名前</summary>
			std::wstring assetFolder;
			/// <summary>
			/// 最初に開くシーン（ゲームのフォルダからの相対パス）。**`resources/game.json` の `startScene`（名前）があればそちら**。
			/// game.json が無いときの既定
			/// </summary>
			std::string startScene = "resources/scenes/main.json";
			/// <summary>
			/// ゲームの C# の dll の名前（拡張子なし。例 "Sandbox.Scripts"）。空なら C# を使わない
			/// </summary>
			std::wstring scriptAssembly;
			std::function<void()> registerGame;
		};

		// --- 作る・壊す ---
		explicit DataDrivenGame(Desc desc);
		~DataDrivenGame() override;

		// --- ゲームの名前とフォルダ ---
		const wchar_t* GetTitle() const override { return desc_.title.c_str(); }
		const wchar_t* GetAssetFolder() const override { return desc_.assetFolder.c_str(); }

		// --- 初期化・終了 ---
		void Initialize() override;
		void Finalize() override;

		// --- 更新・描画 ---
		void Update() override;
		void Draw() override;
		void DrawUI() override { scenes_.DrawUI(); }

		// --- エディタ（ImGui） ---
		void DrawImGui() override;
		void DrawMainMenu() override;
		void DrawGameViewOverlay(float left, float top, float width, float height) override { scenes_.DrawGameViewOverlay(left, top, width, height); }
		void DrawGameViewToolbar() override { scenes_.DrawGameViewToolbar(); }
		bool GameViewOverlayWantsMouse() const override { return scenes_.GameViewOverlayWantsMouse(); }

		// --- 終わるか ---
		bool WantsQuit() const override { return scenes_.WantsQuit(); }

	private:
		// --- 内部の道具 ---
		/// <summary>保存の確認（エフェクトエディタ → シーン）をしてから、Games/<name> を開き直す</summary>
		void SwitchGame(const std::string& name);
		/// <summary>コマンドパレットの命令（ファイル・再生・編集・表示・エフェクト）を足す。外すのは Finalize</summary>
		void RegisterPaletteCommands();
		void DrawNewGamePopup();
		void DrawNewScriptPopup();

		// --- 持っている物 ---
		Desc desc_;
		bool openNewGame_ = false;
		std::array<char, 64> newGameName_ = {}; // 新しいゲームの名前の入力欄（ImGui の InputText に渡す）
		std::string newGameError_;
		bool openNewScript_ = false;
		std::array<char, 64> newScriptName_ = {}; // 新しいスクリプトの名前の入力欄（ImGui の InputText に渡す）
		std::string newScriptError_;
		SceneManager scenes_;
		/// <summary>シーンの切り替え役（名前で開く・再生したまま移る・起動シーン）。scenes_ を指すので、scenes_ より後ろに置く（先に壊れる）</summary>
		std::unique_ptr<SceneFlow> flow_;
		/// <summary>エフェクトエディタ（Debug だけ）。シーンを切り替えても編集中の物が消えないよう、シーンではなくここが持つ</summary>
		std::unique_ptr<EffectEditor> effectEditor_;
		/// <summary>Game Flow Editor（Debug だけ）。シーンを切り替えても残るよう、ここが持つ</summary>
		std::unique_ptr<GameFlowEditor> flowEditor_;
		/// <summary>Input Map Editor（Debug だけ）。シーンを切り替えても残るよう、ここが持つ</summary>
		std::unique_ptr<InputMapEditor> inputEditor_;
	};
}
