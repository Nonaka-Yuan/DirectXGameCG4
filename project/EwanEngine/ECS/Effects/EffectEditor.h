#pragma once
#include <array>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "EffectDrawer.h"
#include "EffectPreview.h"

namespace EwanEngine {

	struct EffectAsset;
	class EffectInstance;

	/// <summary>
	/// エフェクトエディタ（Debug だけ）。`.effect.json` をマウスで作る窓。メニューバーの **Effect** から開く。
	/// </summary>
	/// <remarks>
	/// - **編集するのは JSON そのもの**（読んだ構造体ではない）。値の4つの形がそのまま JSON の形なので、
	///   欄で変えたら JSON を書き換え、毎回 `EffectAsset::Parse` で読み直してプレビューに映す。手で書いた JSON とそのまま行き来できる。
	/// - プレビューは自分の描画先（EffectPreview）で、ゲームと同じ仕上げ。**ゲームのシーンへは保存したときだけ映る**
	///   （保存すると EffectLibrary の読み直しで、シーンで動いている同じエフェクトが変わる。ユーザーと決めた）。
	/// - 時間軸は「頭から N フレーム進める」で好きな時刻へ飛ぶ（乱数は種から作るので、同じ種なら毎回同じ絵）。
	/// - 元に戻すは JSON の写しを積む（ドラッグの間は1つにまとめ、離したときに1手）。
	/// - シーンを切り替えても残る（DataDrivenGame が持つ）。画面の言葉は日本語、JSON のキーと値は英語。
	/// - 窓口の `effecteditor.*` から同じ操作ができる（マウスを使わずに確かめるため）。
	/// </remarks>
	class EffectEditor {
	public:
		// --- 作る・壊す ---
		EffectEditor();
		~EffectEditor();
		EffectEditor(const EffectEditor&) = delete;
		EffectEditor& operator=(const EffectEditor&) = delete;

		// --- 外から見る ---
		/// <summary>今のエディタ（無ければ nullptr）。Assets パネルから開くのに使う</summary>
		static EffectEditor* Active();
		/// <summary>エディタの窓に触っているか（前のフレーム）。そのときシーンの Ctrl+S / Ctrl+Z はエフェクトの方に効く</summary>
		static bool HasFocus();

		// --- 更新と描画 ---
		/// <summary>固定の刻みごと。プレビューを進める（エディタで止めている間も進む）</summary>
		void Update();
		/// <summary>ゲームの描画の途中で呼ぶ。プレビューを描く（描画先が変わるので、呼んだ側が戻す）</summary>
		void Draw();
		/// <summary>窓と、窓の外の小窓（保存の確認・新しいエフェクト・別名で保存）とショートカット</summary>
		void DrawImGui();
		/// <summary>メニューバーの Effect</summary>
		void DrawMainMenu();

		// --- 開く ---
		/// <summary>開く。保存していない変更があれば先に聞く（窓を出す）</summary>
		void RequestOpen(const std::string& name);
		/// <summary>保存していない変更があれば聞いてから、無ければすぐ（ゲームを切り替える前など）</summary>
		void RunAfterSaveCheck(std::function<void()> action);

	private:
		// --- 木の中のノード1つ ---
		struct NodeRef {
			/// <summary>JSON の場所（"/nodes/0/children/1"）</summary>
			std::string path;
			nlohmann::ordered_json* json = nullptr;
			int depth = 0;
			/// <summary>読んだ EffectAsset の中の番号（親が先の順。EffectAsset::Parse と同じ数え方）</summary>
			int index = 0;
		};

		// --- ファイル ---
		bool OpenNow(const std::string& name, std::string* error);
		bool CreateNow(const std::string& nameWithFolder, std::string* error);
		bool SaveNow(std::string* error);
		bool SaveAsNow(const std::string& nameWithFolder, std::string* error);
		void Revert();
		bool IsDirty() const;
		std::string ValidateNewName(const std::string& nameWithFolder) const;

		// --- 元に戻す ---
		/// <summary>変更を1手として積む（ドラッグの途中なら離したときに）</summary>
		void CommitIfChanged(bool force);
		void Undo();
		void Redo();

		// --- 読み直しとプレビュー ---
		/// <summary>JSON が変わっていたら読み直して、今の時刻まで作り直す</summary>
		void ReparseIfChanged();
		/// <summary>頭から frames まで進め直す</summary>
		void Rebuild(float frames);
		/// <summary>プレビューの中のエフェクトの親の置き方（動かしてみる）</summary>
		MyMath::Matrix4x4 RootFrame(float frames) const;
		/// <summary>寿命の終わりまでのおおよその長さ（時間軸の幅）</summary>
		float EstimatedLength() const;

		// --- ノード ---
		std::vector<NodeRef> CollectNodes();
		nlohmann::ordered_json* FindNode(const std::string& path);
		/// <summary>名前か JSON の場所でノードを探して、その場所を返す（無ければ空）</summary>
		std::string ResolveNode(const std::string& nameOrPath);
		void AddNode(bool asChild);
		void DuplicateNode();
		void DeleteNode();
		void MoveNode(int direction);

		// --- 窓の中身（ImGui） ---
		void DrawToolbar();
		void DrawPreview(float width, float height);
		void DrawTree();
		void DrawInspector();
		void DrawEffectSettings();
		void DrawNodeFields(nlohmann::ordered_json& node);
		void DrawTimeline(float height);
		void DrawPopups();
		void DrawOpenList(bool forMenu);

		// --- 窓口 ---
		/// <summary>窓口の effecteditor.* を載せる</summary>
		void RegisterRemoteCommands();
		nlohmann::json StateJson();

		// --- 開いているファイル ---
		std::string name_;
		std::string path_;
		nlohmann::ordered_json doc_;
		/// <summary>保存した時・最後に1手として積んだ時・最後に読んだ時の JSON の文字</summary>
		std::string savedText_;
		std::string committedText_;
		std::string parsedText_;
		std::vector<std::string> undo_;
		std::vector<std::string> redo_;
		std::shared_ptr<EffectAsset> asset_;
		std::vector<std::string> problems_;
		std::vector<std::string> recent_;

		// --- 選んでいる物 ---
		/// <summary>選んでいるノードの JSON の場所。空ならエフェクト全体の設定</summary>
		std::string selected_;
		/// <summary>プレビューで隠しているノード（JSON の場所）</summary>
		std::set<std::string> hidden_;
		std::vector<bool> hiddenIndices_;

		// --- 再生 ---
		std::unique_ptr<EffectInstance> instance_;
		float time_ = 0.0f;
		bool playing_ = true;
		bool loop_ = true;
		float speed_ = 1.0f;
		uint32_t seed_ = 1;
		/// <summary>終わってから頭に戻るまでの待ち（フレーム）</summary>
		float loopWait_ = 0.0f;
		/// <summary>0: 止まったまま、1: 円を描いて動く、2: 行ったり来たり（尾や follow を見る）</summary>
		int motion_ = 0;

		// --- プレビュー ---
		EffectPreview preview_;
		EffectDrawer drawer_;
		EffectPreview::View view_;
		bool grid_ = true;
		float background_ = 0.12f;
		int previewSize_ = 0;
		int lastDrawn_ = 0;
		/// <summary>窓口から頼まれたプレビューの絵の書き出し（描いた直後に書いて答える）</summary>
		std::wstring capturePath_;
		/// <summary>窓口から頼まれたインスペクタの縦の位置（負なら頼まれていない。マウスを使わずに下の欄を撮るため）</summary>
		float inspectorScroll_ = -1.0f;
		uint64_t captureRequest_ = 0;

		// --- 窓 ---
		bool visible_ = false;
		/// <summary>imgui.ini に覚えた「開いていたか・開いていたエフェクト・最近開いた物」を、最初の DrawImGui で戻したか</summary>
		bool settingsApplied_ = false;
		bool wantClose_ = false;
		std::string openRequest_;
		std::function<void()> pending_;
		std::array<char, 128> nameInput_ = {};
		std::string nameError_;
		std::array<char, 64> search_ = {};
		bool commandsRegistered_ = false;
	};
}
