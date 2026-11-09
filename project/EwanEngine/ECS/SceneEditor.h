#pragma once
#include "AssetBrowser.h"
#include "EditorHistory.h"
#include "PlayMode.h"
#include "World.h"
#include <functional>
#include <string>
#include <vector>

namespace EwanEngine {

	class RenderSystem;

	/// <summary>ギズモの道具（Debug ビューで W / E / R）</summary>
	enum class GizmoTool { Translate, Rotate, Scale };

	/// <summary>
	/// 実行中に World を見て直す ImGui のパネル。**Hierarchy（親子の木）・Inspector（選んだものの部品）・Assets（素材の一覧）** の3枚。
	/// </summary>
	/// <remarks>
	/// - 値の書き換え・作る・親を変える・名前を変えるは、その場で効きます。
	///   **消す・部品を外すは予約だけして、次の `ApplyPending` で実行します**（パネルを描くのは描画の後なので、
	///   その場で消すと、もう GPU に積んだ描画が消えた物を指してしまうため）。
	/// - Hierarchy の木は Transform の `parent`（名前）から作ります。ドラッグで親を変えると、画面の上の位置はそのまま（Hierarchy::SetParent）。
	/// - 操作の言葉は日本語、データの名前とパネルの名前は英語。欄の名前は EditorLabels の表から。
	/// - 3枚は、初めて出すときだけ "Engine" パネルと同じ場所に重ねて出します（その後は imgui.ini の配置のまま）。
	/// </remarks>
	class SceneEditor {
	public:
		struct Callbacks {
			std::function<void()> save;
			std::function<void()> reload;
			/// <summary>別のシーンを開く（保存していない変更は捨てる）</summary>
			std::function<void(const std::string& scenePath)> open;
		};

		void DrawImGui(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks);

		/// <summary>予約した変更を World に当てます。更新の頭で呼んでください</summary>
		void ApplyPending(World& world);

		/// <summary>
		/// 新しいスクリプトを作り、ビルドが終わって部品になったら、そのエンティティへ自動で付ける（「+ 部品を足す」の「新しいスクリプト...」）。
		/// 作れなければ false（理由は error）。エンティティは名前で覚える（入れ替えでシーンを作り直すと番号が変わるので）
		/// </summary>
		bool RequestNewScript(const std::string& entityName, const std::string& script, bool open, std::string* error);

		/// <summary>選ぶ（窓口の editor.select から。見た目を確かめるため）</summary>
		void Select(EntityId id) { selected_ = id; }
		EntityId GetSelected() const { return selected_; }
		/// <summary>次に描くときに、そのパネルのタブを前に出す（窓口の editor.focus から）</summary>
		void Focus(std::string panel) { focusRequest_ = std::move(panel); }

		/// <summary>アセットを置く（カメラが見ている地面に）。置いた親を返す。窓口からも使う。`record` なら「作った」を履歴に残す</summary>
		Entity* Place(World& world, const AssetBrowser::Asset& asset, bool record = true);

		/// <summary>元に戻す / やり直すの履歴（窓口の命令も残す）</summary>
		EditorHistory& GetHistory() { return history_; }
		/// <summary>次の ApplyPending で戻す / やり直す（Ctrl+Z / Ctrl+Y。構造を変えるので更新の頭で）</summary>
		void RequestUndo() { pending_.push_back([this](World& w) { history_.Undo(w); }); }
		void RequestRedo() { pending_.push_back([this](World& w) { history_.Redo(w); }); }
		/// <summary>消す（子とプレハブの部品も）。履歴に残してから、更新の頭で消す</summary>
		void RequestDelete(World& world, EntityId id);
		AssetBrowser& GetAssets() { return assets_; }

		// ---- Game パネルの上（SceneEditorGizmo.cpp） ----

		/// <summary>
		/// 「Game」パネルの絵の上: Tab で Game / Debug ビューを切り替え、Debug ビューでは自由なカメラ・クリックで選ぶ・ギズモ
		/// </summary>
		void DrawGameViewOverlay(World& world, RenderSystem* render, float left, float top, float width, float height);

		/// <summary>「Game」パネルの絵の上の帯: 真ん中に 再生・停止・持ち帰り・一時停止・コマ送り のアイコン、右にゲームのフレーム数</summary>
		void DrawGameViewToolbar(World& world);

		/// <summary>
		/// 画面の点（0〜1。左上が (0,0)）で選ぶ（クリックと同じ）。同じ点をもう一度選ぶと、奥の物へ移る。当たらなければ選びを外して nullptr
		/// </summary>
		Entity* PickAt(World& world, RenderSystem* render, float u, float v);

		void SetTool(GizmoTool tool) { tool_ = tool; }
		GizmoTool GetTool() const { return tool_; }
		/// <summary>ギズモの軸を、自分の向き（ローカル）にするか、ワールドの向きにするか</summary>
		void SetLocalSpace(bool local) { localSpace_ = local; }
		bool IsLocalSpace() const { return localSpace_; }

		/// <summary>前のフレームで、ギズモの上にマウスがあったか・ギズモを動かしていたか</summary>
		bool GizmoWantsMouse() const { return gizmoWantsMouse_; }

		/// <summary>再生・停止（シーンが持つ。エディタはボタンとキーで頼むだけ）</summary>
		void SetPlayMode(PlayMode* playMode) { playMode_ = playMode; }

	private:
		void DrawHierarchy(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks);
		void DrawHierarchyNode(World& world, Entity& entity);
		void DrawInspector(World& world);
		PlayMode* playMode_ = nullptr;

		EntityId selected_ = kInvalidEntity;
		std::vector<std::function<void(World&)>> pending_;
		std::string focusRequest_;
		AssetBrowser assets_;

		/// <summary>自由なカメラ（右ボタンで見回す・WASDQE で飛ぶ・中ボタンで横へ・ホイールで前後・F で選んだ物へ）</summary>
		void UpdateFreeCamera(World& world, RenderSystem* render, bool hovered);
		/// <summary>選んでいる物の手前へ自由なカメラを動かす（Debug ビューの「寄る」）</summary>
		void FocusSelected(World& world, RenderSystem* render);
		/// <summary>選んだ物を囲む黄色の箱（モデルの箱をワールドへ）</summary>
		void DrawSelectionBox(World& world, RenderSystem* render);

		GizmoTool tool_ = GizmoTool::Translate;
		bool localSpace_ = false;
		/// <summary>同じ点をもう一度クリックしたら奥の物へ（前に選んだ点）</summary>
		float lastPickU_ = -1.0f;
		float lastPickV_ = -1.0f;
		/// <summary>右ボタン・中ボタンを絵の上で押し始めたか（押したまま絵の外へ出てもカメラを動かし続ける）</summary>
		bool looking_ = false;
		bool panning_ = false;
		bool gizmoWantsMouse_ = false;

		EditorHistory history_;
		/// <summary>Inspector で値をいじり始めたときの写し（選んだ物と直接の子。名前を変えると子の parent も変わるため）。いじり終わったら履歴へ</summary>
		std::vector<EditorHistory::Snapshot> inspectorBefore_;
		bool inspectorEditing_ = false;
		/// <summary>ビルドを待って付けるスクリプトと、付ける先のエンティティの名前。空なら待っていない</summary>
		std::string waitingScript_;
		std::string waitingEntity_;
		// 「+ 部品を足す」の「新しいスクリプト...」の小窓
		bool openNewScriptPopup_ = false;
		char newScriptInput_[64] = {};
		std::string newScriptError_;
		/// <summary>ギズモで動かし始めたときの写し</summary>
		std::vector<EditorHistory::Snapshot> gizmoBefore_;
		bool gizmoEditing_ = false;
		/// <summary>向きを示す立方体（Debug ビューの右上）の上にマウスがあったか（クリックで選ぶのを止める）</summary>
		bool overViewCube_ = false;
	};
}
