#pragma once
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ECS/ISystem.h"
#include "ECS/Entity.h"
#include "UILayout.h"

namespace EwanEngine {

	class Font;

	/// <summary>
	/// 画面の 2D（UIRect ＋ Image / Label）を描きます（MVC の View）。シーンの `"systems"` に `"UI"` を、Render より後に並べます。
	/// </summary>
	/// <remarks>
	/// - 基準の 1920x1080 で書いた値を、**画面の高さに合わせて**伸縮します（倍率 = 画面の高さ / 1080）。
	///   横は `anchor` で寄せるので、横に広い画面では左右の端の物が端に付いたまま、真ん中が広がります。
	/// - **GPU の物（Sprite・Text・Font）はここが持つ**（部品は持たない）。作る・捨てるのは Update、置いて描くのは DrawUI（トーンマップの後の画面の絵に描く）。
	///   捨てるときは GPU が使い終わってから（DeferDelete）。
	/// - フォントは「ファイル × 太さ × 実際の字の大きさ」ごとに1つ作って覚える（画面の大きさに合わせて描き直すので、にじまない）。
	///   字の大きさを毎フレーム変えると、そのたびにフォントができるので、動かすなら UIRect で動かす。
	/// - 描く順は UIRect の `order`（同じなら作った順）。同じエンティティに Image と Label があれば、絵の上に文字。
	/// - 状態ごとの見た目（UIStates）もここで進める（本当の時間で。止めている間も）。描くのは見た目の値、当たりは保存してある値。
	/// </remarks>
	class UISystem : public ISystem {
	public:
		static constexpr float kReferenceWidth = 1920.0f;
		static constexpr float kReferenceHeight = 1080.0f;

		// --- 作る・壊す ---
		UISystem();
		~UISystem() override;

		// --- 更新・描画 ---
		void Update(World& world) override;
		/// <summary>止めている間も絵と文字を作る（編集で変えた UI が見えるように）</summary>
		bool RunsWhileStopped() const override { return true; }
		void DrawUI(World& world) override;

		/// <summary>どこへ・どの倍率で描くか（基準の画素 → 描き先の画素: origin + 基準 × scale）</summary>
		struct DrawView {
			MyMath::Vector2 origin = { 0.0f, 0.0f };
			float scale = 1.0f;
			/// <summary>根（画面）の横幅（基準の画素。縦は 1080）。縦横比を変えて見るときに変える</summary>
			float rootWidth = 1920.0f;
		};
		/// <summary>
		/// 今の描き先へ UI を描く。ゲームの絵（DrawUI）と、エディタの UI パネルのプレビュー（UIPreview）が同じ関数を使う。
		/// 描き先の大きさは Sprite::SetTargetSize で（画面以外へ描くとき）
		/// </summary>
		void DrawTo(World& world, const DrawView& view);

		// --- エディタ・窓口からの操作 ---
		/// <summary>
		/// ゲームの絵に UI を描かない（エディタの UI パネルが「ゲームの絵」を背景にしている間。背景に UI が二重に見えないように）。
		/// シーンを読み直してもシステムは作り直されるので static に持つ。UI パネルが毎フレーム入れる
		/// </summary>
		static inline bool hideOnScreen = false;

		/// <summary>
		/// 窓口（ui.hover / ui.press）から動かす、マウスの代わりの指。active の間は、マウスの代わりに entity の上に乗っている（down なら押している）ことにする。
		/// 再生中だけ効く。OS の入力を通さないので、ユーザーの操作と混ざらない。シーンを読み直すと消える
		/// </summary>
		struct RemotePointer {
			bool active = false;
			EntityId entity = kInvalidEntity;
			bool down = false;
		};
		static inline RemotePointer remotePointer;

		// --- パッド・キーで選ぶ ---
		/// <summary>
		/// パッド・キーで選んでいるボタン（無ければ kInvalidEntity）。UIStates の selected の見た目になり、決定（Submit）で押せる。
		/// 選ぶのは Navigate（何も選んでいなければ Button.selectFirst の物）、C# の FocusUI、窓口の ui.focus。
		/// 再生中、selectFirst のボタンが選べるようになった（見えた）とき、何も選んでいなければそれを選ぶ。シーンを読み直すと消える
		/// </summary>
		static inline EntityId focus = kInvalidEntity;
		/// <summary>
		/// 選ぶ・決めるの割り当ての表（ゲームのフォルダから）。操作は `Navigate`（2軸）と `Submit`（ボタン）。
		/// ファイルが無い・操作が書いていなければ、エンジンの既定（矢印・十字キー / Enter・A）
		/// </summary>
		static constexpr const char* kInputMapPath = "resources/input/ui.json";
		/// <summary>選べるか（見えていて押せるボタン）を確かめて選ぶ</summary>
		static bool SetFocus(World& world, EntityId id);
		/// <summary>from から dir（画面の向き。下が +Y）の方の、いちばん近い選べるボタン。無ければ kInvalidEntity。from が無ければ selectFirst の物</summary>
		static EntityId NextFocus(World& world, EntityId from, const MyMath::Vector2& dir, float rootWidth);

	private:
		struct Proxy;

		// --- 内部の道具 ---
		/// <summary>"engine:NotoSansJP" → エンジンの fonts の中のファイル。それ以外はゲームのフォルダからのパス</summary>
		Font* GetFont(const std::string& name, int weight, float pixelSize);
		/// <summary>知らない物は1回だけ問題として報告する</summary>
		void ReportOnce(const std::string& key, const std::string& message);
		float CurrentScale() const;
		/// <summary>ボタン: カーソルの下の手前の物を探し、押して離したら OnUIAction の控えを入れる。状態（色）も決める</summary>
		void UpdateButtons(World& world, const std::vector<UILayout::Node>& nodes, float rootWidth);

		// --- 持ち物 ---
		std::unordered_map<EntityId, std::unique_ptr<Proxy>> proxies_;
		std::map<std::string, std::unique_ptr<Font>> fonts_;
		std::unordered_set<std::string> reported_;
		/// <summary>最後に回した World（壊すときにボタンの控えを消す）</summary>
		World* world_ = nullptr;
		/// <summary>前の更新で remotePointer が押していたか（押した瞬間・離した瞬間を作る）</summary>
		bool remoteWasDown_ = false;
		/// <summary>決定（Submit）を押している間（離したら押したことにする）</summary>
		bool submitHeld_ = false;
		/// <summary>前の更新で決定を押していたか（押した瞬間を作る）</summary>
		bool submitPrev_ = false;
		/// <summary>前の更新の Navigate の向き（画面の向き。上下左右のどれか1つか 0。入れた瞬間だけ動かす）</summary>
		MyMath::Vector2 navPrev_ = { 0.0f, 0.0f };
		/// <summary>
		/// 前の更新でも読んでいたか。読み始め（シーンに入った・再生を始めた）は、今の押し具合を覚えるだけで動かさない
		/// （前のシーンで決定を押したまま移ると、次のシーンのボタンを押してしまうため）
		/// </summary>
		bool inputPrimed_ = false;
		/// <summary>
		/// 前の更新で選べた selectFirst のボタン。新しく選べるようになった物（シーンに入った・メニューを開いた）を、何も選んでいなければ選ぶ。
		/// 毎回選び直さないのは、マウスで外したのを次に出るまで尊重するため
		/// </summary>
		std::unordered_set<EntityId> firstShown_;

		// --- パッド・キーで選ぶ（内部） ---
		/// <summary>パッド・キーで選ぶ（Navigate で動かす・Submit で押す。割り当ては kInputMapPath）。UpdateButtons の中で</summary>
		void UpdateFocus(World& world, const std::vector<UILayout::Node>& nodes, float rootWidth, bool mouseClicked);
	};
}
