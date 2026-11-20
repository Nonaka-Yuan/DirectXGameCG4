#pragma once
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "InputMap.h"

namespace EwanEngine {

	//=============================================================================
	// InputMapEditor（割り当ての表を直す窓）
	//=============================================================================


	/// <summary>
	/// Input Map Editor（Debug だけ）。ゲームの割り当ての表（resources/input/*.json）を直す窓。
	/// </summary>
	/// <remarks>
	/// - 編集するのは InputMapLibrary の表の**写し**。触り終わったらすぐ保存し、Library が配り直す（再生中でもすぐ効く）。元に戻すは無い（git で戻す）。
	/// - 外（手・窓口の inputmap.set）で書き換わったら、こちらで直していない間に写し直す。
	/// - 割り当ては札を押して「押して決める」か、右クリックで一覧から選ぶ。待っている間と離すまでは EditorView::SetCapturingInput でゲームへの入力を止める。
	/// - DataDrivenGame が持つ（シーンを切り替えても消えない）。窓口の命令は inputmap.editor / inputmap.editor.state / inputmap.capture。
	/// - 設計は docs/design/input_map_editor.md。
	/// </remarks>
	class InputMapEditor {
	public:
		// --- 作る・壊す ---
		InputMapEditor();
		~InputMapEditor();
		InputMapEditor(const InputMapEditor&) = delete;
		InputMapEditor& operator=(const InputMapEditor&) = delete;

		// --- 窓 ---
		/// <summary>メニューバーの Game</summary>
		void DrawMainMenu();
		/// <summary>窓（出していなくても、押して決める・保存・写し直しは回す）</summary>
		void DrawImGui();
		/// <summary>出す・隠す。出すときにファイルの一覧を読み、初めてなら default.json を開く</summary>
		void Show(bool visible);

	private:
		/// <summary>押して決めている所</summary>
		struct Capture {
			enum class Phase {None,Waiting,Releasing} phase = Phase::None;
			int action = -1;
			/// <summary>割り当ての番号。-1 なら新しく足す</summary>
			int binding = -1;
			/// <summary>上下左右の4つのどれか（0〜3）。-1 なら割り当て1つぶん</summary>
			int part = -1;
			/// <summary>決めたら次の向きへ続ける（「+ 上下左右（4つ）」で 上 → 下 → 左 → 右）</summary>
			bool chain = false;
			/// <summary>待つ残りの秒（本当の時間）</summary>
			float secondsLeft = 0.0f;
			/// <summary>決めた物（離すまでゲームへの入力を止めておく）</summary>
			InputControl decided;
		};

		// --- ファイル ---
		/// <summary>ファイルを開く（直しかけは先に保存する）</summary>
		void Open(const std::string& path);
		/// <summary>外で書き換わった表を写し直す（こちらで直していない・待っていないときだけ）</summary>
		void SyncFromLibrary();
		/// <summary>写しを保存する（Library が配り直す）</summary>
		void Commit();
		/// <summary>今の表を写して resources/input/<名前>.json を作って開く。できなければ false（理由は newFileError_）</summary>
		bool CreateMapFile(const std::string& name);

		// --- 編集（どれも changed_ を立てるだけ。保存は DrawImGui の頭の Commit） ---
		void AddAction();
		void RemoveAction(int index);
		/// <summary>名前を変える。空・重なりなら false（理由は renameError_）</summary>
		bool RenameAction(int index, const std::string& name);
		/// <summary>決めた物を写しに入れる。binding が -1 なら新しく足す（part があれば上下左右の4つの形）。入れた割り当ての番号を返す</summary>
		int ApplyControl(int action, int binding, int part, const InputControl& control);

		// --- 押して決める ---
		void StartCapture(int action, int binding, int part, bool chain);
		void CancelCapture();
		/// <summary>毎フレーム。押し始めた物を拾う・時間切れ・離すのを待つ</summary>
		void UpdateCapture(float deltaSeconds);

		// --- 調べる ---
		/// <summary>resources の JSON と scripts の C# から "名前" を探す（usages_ に入れる）</summary>
		void FindUsages(const std::string& name);
		/// <summary>窓口の答え（inputmap.editor.state）</summary>
		nlohmann::json StateJson() const;

		// --- 窓の中身（ImGui。Debug だけ） ---
		void DrawToolbar();
		void DrawActionList();
		void DrawActionFields(int index);
		/// <summary>割り当ての札1つ（押すと押して決める・右クリックで一覧から選ぶ）</summary>
		void DrawChip(int action, int binding, int part);
		void DrawNewFilePopup();

		// --- 編集中の表 ---
		/// <summary>開いているファイル（resources/input/<名前>.json）</summary>
		std::string path_;
		/// <summary>編集中の写し</summary>
		InputMap map_;
		/// <summary>写した元（Library が配っている表）。違う物になったら、外で書き換わった</summary>
		std::shared_ptr<InputMap> source_;
		/// <summary>読めたか。読めないファイルは書かない（空の表で上書きしないように）</summary>
		bool readable_ = false;
		bool changed_ = false;
		bool visible_ = false;
		/// <summary>resources/input の一覧（窓を出したとき・作ったときに読む）</summary>
		std::vector<std::string> files_;
		int selected_ = -1;
		Capture capture_;
		/// <summary>2つ以上の操作に入っている物（名前 → 操作の名前）。毎フレーム作る</summary>
		std::map<std::string, std::vector<std::string>> shared_;

		// --- 調べた結果・欄 ---
		std::string usagesOf_;
		std::vector<std::string> usages_;
		std::string renameError_;
		bool openNewFile_ = false;
		std::array<char, 64> newFileName_{};
		std::string newFileError_;
	};
}