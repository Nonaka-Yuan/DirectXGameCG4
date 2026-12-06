#pragma once
#include <array>
#include <memory>
#include <functional>
#include <string>
#include <vector>

#include "AssetBrowser.h"
#include "EditorHistory.h"
#include "PlayMode.h"
#include "World.h"
#include "UI/UIEdit.h"
#include "UI/UIPreview.h"
#include "UI/UIMotionEditor.h"

namespace EwanEngine {

	class RenderSystem;
	class UISystem;
	namespace Hierarchy { struct Tree; }

	/// <summary>ギズモの道具（Debug ビューの左上の帯のボタンで選ぶ。W / E / R のキーはゲームに渡す）</summary>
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

		// --- 描く・更新の頭 ---
		void DrawImGui(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks);

		/// <summary>予約した変更を World に当てます。更新の頭で呼んでください</summary>
		void ApplyPending(World& world);

		/// <summary>
		/// 新しいスクリプトを作り、ビルドが終わって部品になったら、そのエンティティへ自動で付ける（「+ 部品を足す」の「新しいスクリプト...」）。
		/// 作れなければ false（理由は error）。エンティティは名前で覚える（入れ替えでシーンを作り直すと番号が変わるので）
		/// </summary>
		bool RequestNewScript(const std::string& entityName, const std::string& script, bool open, std::string* error);

		// --- 選ぶ・置く・消す・履歴 ---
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

		// --- Game パネルの上（SceneEditorGizmo.cpp） ---
		/// <summary>
		/// 「Game」パネルの絵の上: Tab で Game / Debug ビューを切り替え、Debug ビューでは自由なカメラ・クリックで選ぶ・ギズモ
		/// </summary>
		void DrawGameViewOverlay(World& world, RenderSystem* render, float left, float top, float width, float height);

		/// <summary>「Game」パネルの絵の上の帯: 真ん中に 再生・停止・持ち帰り・一時停止・コマ送り のアイコン、右にゲームのフレーム数</summary>
		void DrawGameViewToolbar(World& world, RenderSystem* render);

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

		// --- UI パネル（SceneEditorUI.cpp。docs/design/ui_editor.md の ②） ---
		/// <summary>UI パネルの見え方（拡大・移動・縦横比・背景）。窓口の ui.view も書き換える</summary>
		struct UIView {
			/// <summary>1 で枠に収まる大きさ</summary>
			float zoom = 1.0f;
			/// <summary>収まる位置からのずれ（パネルの画素）</summary>
			MyMath::Vector2 pan = { 0.0f, 0.0f };
			/// <summary>UIAspects() の番号</summary>
			int aspect = 0;
			bool gameBackground = false;
			MyMath::Vector4 color = { 0.18f, 0.2f, 0.24f, 1.0f };
			bool snapGrid = false;
			float grid = 10.0f;
			/// <summary>見せる・直す状態（normal 以外なら、選んだ物と子をこの状態で描き、パネルと Inspector で直した値は UIStates のこの状態へ入る）</summary>
			std::string state = "normal";
			/// <summary>下にタイムライン（動きを作る）を出す</summary>
			bool timeline = false;
			/// <summary>タイムラインをカーブ（値のグラフ）で見る。false ならキーの表示（行ごとの菱形）</summary>
			bool curve = false;
		};
		UIView& GetUIView() { return uiView_; }
		/// <summary>UI パネルのタイムラインの中身（窓口の uimotion.* も使う）</summary>
		UIMotionEditor& GetUIMotionEditor() { return uiMotion_; }
		/// <summary>タイムラインで選ぶトラックとキー（-1 で無し）。窓口の uimotion.set</summary>
		void SelectUIMotionKey(int track, int key) { uiKeyTrack_ = track; uiKey_ = key; }
		/// <summary>
		/// UI の編集（パネルでつかむ・Inspector の欄・窓口の ui.drag）を、保存してある値ではない所へ入れる入れ替えを始める。
		/// 録画中で entity が動きの対象かその子孫なら動きのキーへ、「状態」が normal 以外なら UIStates のその状態へ。どちらでもなければ nullptr（そのまま保存してある値）
		/// </summary>
		std::unique_ptr<UIEditRedirect> BeginUIEdit(World& world, Entity& entity);
		/// <summary>BeginUIEdit が何かへ入れるなら、その説明（パネルと Inspector の帯に出す）。入れないなら空</summary>
		std::string UIEditTarget(World& world, const Entity& entity) const;
		/// <summary>縦横比の候補（名前と 横 / 縦）。0 は今のウィンドウ</summary>
		static const std::vector<std::pair<std::string, float>>& UIAspects();
		/// <summary>今の縦横比での根の横幅（基準の画素）</summary>
		float UIRootWidth() const;
		/// <summary>描画の途中（Draw）で呼ぶ。UI パネルが開いていれば、UI だけの絵を描く。描いたら true（呼んだ側が描き先を戻す）</summary>
		bool RenderUIPreview(World& world, UISystem* ui);
		/// <summary>UI パネルの絵を前のフレームに描いたか</summary>
		bool UIPreviewDrawn() const { return uiPreview_ && uiPreview_->GetWidth() > 0; }

	private:
		// --- パネルごとの中身 ---
		void DrawHierarchy(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks);
		void DrawHierarchyNode(World& world, Entity& entity, const Hierarchy::Tree& tree);
		void DrawInspector(World& world);
		void DrawUIPanel(World& world);

		// --- 選び・予約 ---
		PlayMode* playMode_ = nullptr;

		EntityId selected_ = kInvalidEntity;
		std::vector<std::function<void(World&)>> pending_;
		std::string focusRequest_;
		AssetBrowser assets_;

		// --- Game パネルの上（SceneEditorGizmo.cpp） ---
		/// <summary>自由なカメラ（右ボタンで見回す・WASDQE で飛ぶ・中ボタンで横へ・ホイールで前後。選んだ物へ寄るのは「寄る」のボタン）</summary>
		void UpdateFreeCamera(World& world, RenderSystem* render, bool hovered);
		/// <summary>選んでいる物の手前へ自由なカメラを動かす（Debug ビューの「寄る」）</summary>
		void FocusSelected(World& world, RenderSystem* render);
		/// <summary>選んだ物を囲む黄色の箱（モデルの箱をワールドへ）</summary>
		void DrawSelectionBox(World& world, RenderSystem* render);
		/// <summary>Debug ビューで、ゲームのカメラの視錐台を線で見せるか </summary>
		void DrawGameCameraFrustum(World& world);
		/// <summary>Debug ビュー: CameraFollow の見る点・カメラへの線・壁に当たった所と、CameraZone の箱（選んだ物・入っている物は濃く）</summary>
		void DrawCameraRigs(World& world);

		GizmoTool tool_ = GizmoTool::Translate;
		bool localSpace_ = false;
		bool showGameFrustum_ = false;
		/// <summary>同じ点をもう一度クリックしたら奥の物へ（前に選んだ点）</summary>
		float lastPickU_ = -1.0f;
		float lastPickV_ = -1.0f;
		/// <summary>右ボタン・中ボタンを絵の上で押し始めたか（押したまま絵の外へ出てもカメラを動かし続ける）</summary>
		bool looking_ = false;
		bool panning_ = false;
		bool gizmoWantsMouse_ = false;

		// --- 元に戻すの履歴・Inspector ---
		EditorHistory history_;
		/// <summary>Inspector で値をいじり始めたときの写し（選んだ物と直接の子。名前を変えると子の parent も変わるため）。いじり終わったら履歴へ</summary>
		std::vector<EditorHistory::Snapshot> inspectorBefore_;
		bool inspectorEditing_ = false;
		/// <summary>ビルドを待って付けるスクリプトと、付ける先のエンティティの名前。空なら待っていない</summary>
		std::string waitingScript_;
		std::string waitingEntity_;
		// 「+ 部品を足す」の「新しいスクリプト...」の小窓
		bool openNewScriptPopup_ = false;
		std::array<char, 64> newScriptInput_ = {};
		std::string newScriptError_;
		/// <summary>ギズモで動かし始めたときの写し</summary>
		std::vector<EditorHistory::Snapshot> gizmoBefore_;
		bool gizmoEditing_ = false;
		/// <summary>向きを示す立方体（Debug ビューの右上）の上にマウスがあったか（クリックで選ぶのを止める）</summary>
		bool overViewCube_ = false;

		// --- UI パネル ---
		UIView uiView_;
		std::unique_ptr<UIPreview> uiPreview_;
		/// <summary>このフレームの ImGui で決めた描き方（Draw で使う）</summary>
		UIPreview::Params uiParams_;
		bool uiWantsPreview_ = false;
		/// <summary>シーンに UI システムがあるか（前の Draw で見た）</summary>
		bool uiHasSystem_ = true;
		bool uiDragging_ = false;
		/// <summary>つかんでから実際に動かしたか（クリックだけなら履歴に残さない）</summary>
		bool uiDragMoved_ = false;
		UIEdit::Handle uiHandle_ = UIEdit::Handle::Move;
		UILayout::Rect uiStart_;
		MyMath::Vector2 uiStartMouse_ = { 0.0f, 0.0f };
		EntityId uiDragEntity_ = kInvalidEntity;
		std::vector<EditorHistory::Snapshot> uiBefore_;
		std::vector<UIEdit::Guide> uiGuides_;
		bool uiPanning_ = false;
		/// <summary>同じ点をもう一度クリックしたら奥の物へ（前にクリックした点。基準の画素）</summary>
		MyMath::Vector2 uiLastClick_ = { -1.0e9f, -1.0e9f };

		// --- タイムライン ---
		UIMotionEditor uiMotion_;
		/// <summary>選んでいるキー（トラックとキーの番号。-1 なら無し）</summary>
		int uiKeyTrack_ = -1;
		int uiKey_ = -1;
		bool uiKeyDragging_ = false;
		std::array<char, 64> uiNewMotion_ = {};
		std::string uiMotionError_;
		/// <summary>前のフレームにタイムラインを出していたか（閉じたら見せるのをやめる）</summary>
		bool uiTimelineWasShown_ = false;
		/// <summary>カーブでつかんで動かす成分（X/Y・R/G/B/A の番号）と、つかんでいる間の縦の範囲</summary>
		int uiCurveComponent_ = 0;
		bool uiCurveDrag_ = false;
		float uiCurveLo_ = 0.0f;
		float uiCurveHi_ = 1.0f;
		void DrawUITimeline(World& world, float height);
	};
}
