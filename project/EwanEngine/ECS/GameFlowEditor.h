#pragma once
#include <string>
#include <vector>

#include "GameFlow.h"

namespace EwanEngine {

	/// <summary>
	/// Game Flow Editor (Debug だけ)。メニューバーの **Game** から開く。シーンを箱、出口を線で描く
	/// </summary>
	/// <remarks>
	/// - **変えたらすぐ resources/game_flow.json に保存する**（触り終わったフレームに1回）。保存の確認・元に戻すは無い（git で戻す）。
	/// - 今開いているシーンを水色の枠、起動シーンに Start、最後に通った出口を太い線で出す（再生中に流れを追える）。
	/// - キャンバスは ImGui の描画リストで自分で描く（ノードのライブラリは ImGui 1.92 に合わないので,とりあえず使わない）。当たりはマウスの位置で自分で調べる。
	/// - シーンを切り替えても残る（DataDrivenGame が持つ）。窓口の flow.editor で出し入れできる。 
	/// </remarks>
	class GameFlowEditor {
	public:
		// --- 作る・壊す ---
		GameFlowEditor();
		~GameFlowEditor();
		GameFlowEditor(const GameFlowEditor&) = delete;
		GameFlowEditor& operator=(const GameFlowEditor&) = delete;

		// --- 窓 ---
		/// <summary>メニューバーの Game</summary>
		void DrawMainMenu();
		/// <summary>窓（出していなければ何もしない）</summary>
		void DrawImGui();
		/// <summary>出す・隠す。出すときにファイルの表を写し直す</summary>
		void Show(bool visible);

	private:
		// --- 読み直し・保存 ---
		/// <summary>GameFlow の表を写し直す（窓を出したとき・読み直し）</summary>
		void Reload();
		/// <summary>表を保存する（changed_ が立っていて、どの欄も触っていないフレームに1回）</summary>
		void Commit();

		// --- 編集（どれも changed_ を立てるだけ。保存は Commit） ---
		/// <summary>シーンの箱の番号（無ければ -1）</summary>
		int FindNode(const std::string& scene) const;
		/// <summary>箱を置く（もうあれば何もしない）</summary>
		void AddNode(const std::string& scene, MyMath::Vector2 position);
		/// <summary>箱を外す（そのシーンから出る線・入る線も消す）</summary>
		void RemoveNode(int index);
		/// <summary>新しい出口（名前は next, next2, ...）。番号を返す</summary>
		int AddExit(const std::string& from, const std::string& to);
		void RemoveExit(int index);
		/// <summary>起動シーンにする（game.json の startScene。SceneFlow に頼む）</summary>
		void SetStartup(const std::string& scene);

		// --- 窓の中身（ImGui。Debug だけ） ---
		void DrawToolbar();
		void DrawCanvas();
		void DrawSidePanel();
		void DrawNodeFields(int index);
		void DrawExitFields(int index);
		void DrawValues();

		// --- 編集中の表 ---
		/// <summary>編集中の写し（変えたらすぐ保存する）</summary>
		GameFlow::Graph graph_;
		std::vector<std::string> problems_;
		/// <summary>開けるシーンの名前（窓を出した時。保存した時に読む。）</summary>
		std::vector <std::string> sceneNames_; 

		/// <summary>game.json の startScene（同じく毎フレーム読まない）</summary>
		std::string startup_;
		bool visible_ = false;
		bool changed_ = false;

		// --- キャンバス ---
		float scrollX_ = 0.0f;
		float scrollY_ = 0.0f;
		int selectedNode_ = -1;
		int selectedExit_ = -1;
		int draggingNode_ = -1;
		/// <summary>線を引いている元の箱（-1 で引いていない）と、付け替えている出口（-1 なら新しい出口）</summary>
		int linkFrom_ = -1;
		int linkExit_ = -1;
		/// <summary>右クリックした箱（-1 で空いた所）と、その場所（グラフの座標）</summary>
		int contextNode_ = -1;
		MyMath::Vector2 contextPosition_{ 0.0f, 0.0f };
	};

}

