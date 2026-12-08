#pragma once
#include <memory>
#include <string>
#include <vector>

#include "ECS/IComponent.h"
#include "Math/MyMath.h"
#include "ECS/Entity.h"

/// 画面の 2D（HUD・メニュー）の部品。**場所（UIRect）と中身（Image・Label）を分けます**（3D の Transform と MeshRenderer と同じ関係）。
///
/// 座標は**基準の 1920x1080 で書きます**。実際の画面の大きさには、高さを合わせて伸縮します（UISystem）。
/// 置き方は Unity の RectTransform と同じ（`anchorMin` / `anchorMax` で伸びる・`parent` の四角の中に置く）。docs/design/ui_editor.md

namespace EwanEngine {

	struct UIMotionAsset;

	//=============================================================================
	// 見た目の値（UIShown）
	//=============================================================================


	/// <summary>
	/// 見た目の値（保存してある値に、状態（③b からは動きも）を重ねた後）。UIRect・Image・Label の動かせる値だけ
	/// </summary>
	struct UIShown {
		MyMath::Vector2 position = { 0.0f, 0.0f };
		MyMath::Vector2 size = { 100.0f, 100.0f };
		MyMath::Vector2 pivot = { 0.0f, 0.0f };
		MyMath::Vector2 scale = { 1.0f, 1.0f };
		float opacity = 1.0f;
		bool visible = true;
		MyMath::Vector4 imageColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		float fillAmount = 1.0f;
		std::string texture;
		MyMath::Vector4 labelColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		MyMath::Vector4 shadowColor = { 0.0f, 0.0f, 0.0f, 0.0f };
		float fontSize = 40.0f;
		std::string text;

		/// <summary>保存してある値（部品が無い値は既定のまま）</summary>
		static UIShown FromAuthored(const Entity& entity);  // UIStates.cpp
	};

	//=============================================================================
	// 流れている動き（UIMotionPlaying）
	//=============================================================================


	/// <summary>流れている動き1つ（UIRect の runtime が持つ。保存しない）</summary>
	struct UIMotionPlaying {
		std::string name;
		std::shared_ptr<const UIMotionAsset> asset;
		/// <summary>流し始めてからの秒</summary>
		float time = 0.0f;
		/// <summary>流し始めた順（同じ値を set する動きは、後から流した物が勝つ）</summary>
		uint64_t sequence = 0;
		/// <summary>終わったら visible を false にする（HideUI）</summary>
		bool hide = false;
		/// <summary>終わった（hold なら最後の値のまま残る）</summary>
		bool finished = false;
		/// <summary>トラックごとの対象（流した物から子の名前で探した物）</summary>
		std::vector<EntityId> targets;
	};

	//=============================================================================
	// UIRect 部品
	//=============================================================================


	/// <summary>
	/// 画面の上の四角（Unity の RectTransform）。Image・Label はこれを見て描く場所を決めます。
	/// </summary>
	/// <remarks>
	/// - `parent`: 親の UI の名前。空なら画面が親。親の四角の中に置く（親を消す・隠すと子も）。
	/// - `anchorMin` / `anchorMax`: 親の四角の中の割合（(0,0) 左上〜(1,1) 右下）。同じなら点、違えばその間に伸びる。
	/// - `pivot`: 自分の四角のどこを基準の点にするか（(1,0) なら右上の角）。
	/// - `position`: 基準の点の、アンカーの点（anchorMin〜anchorMax を pivot の割合で分けた点）からのずれ（基準 1920x1080 のピクセル。右・下が正）。
	/// - `size`: 伸びない向きは大きさそのもの。伸びる向きは「アンカーの幅からの差」（-48 なら左右 24 ずつ内側）。
	/// - `order`: 兄弟の中で描く順（大きいほど手前）。同じなら作った順。子は親の上に描く。
	/// - `scale`: 基準点を中心に、子ごと拡大する（Unity の localScale。字も拡大した大きさで描き直す）。当たり（ボタン）も広がる。
	/// - `opacity`: 不透明度。子にも掛かる（親を薄くすれば中身ごと薄くなる）。
	/// - 状態（UIStates）で変わった値は、ここには書かない（見た目の値だけ。docs/design/ui_editor.md の ③）。
	/// - 前の `anchor`（1点）は anchorMin = anchorMax として読む（保存は新しいキー）。
	/// - `worldAnchor`: 3D の点に置く（根の UI だけ）。画面の代わりに「`worldPoint` をカメラで写した点（大きさ 0 の四角）」を親にする。
	///   `position` はそこからの画素のずれ。`worldFollow` に 3D の物の名前を書くと、`worldPoint` はその物の位置からのずれになる（付いていく）。
	///   写すのは RenderSystem が直前に描いたカメラ（`EditorView::GetLastView`）。カメラの後ろ・付いていく物が無いときは出さない。
	/// 四角を解くのは `UILayout`。
	/// </remarks>
	class UIRectComponent : public IComponent {
	public:
		std::string parent;
		MyMath::Vector2 anchorMin = { 0.0f, 0.0f };
		MyMath::Vector2 anchorMax = { 0.0f, 0.0f };
		MyMath::Vector2 position = { 0.0f, 0.0f };
		MyMath::Vector2 size = { 100.0f, 100.0f };
		MyMath::Vector2 pivot = { 0.0f, 0.0f };
		MyMath::Vector2 scale = { 1.0f, 1.0f };
		float opacity = 1.0f;
		int order = 0;
		bool visible = true;
		/// <summary>3D の点に置く（根の UI だけ。親の UI があれば使わない）</summary>
		bool worldAnchor = false;
		/// <summary>置く 3D の点（m）。worldFollow があれば、その物の位置からのずれ</summary>
		MyMath::Vector3 worldPoint = { 0.0f, 0.0f, 0.0f };
		/// <summary>付いていく 3D の物の名前。空なら worldPoint そのもの</summary>
		std::string worldFollow;

		struct Runtime {
			/// <summary>見た目の値があるか（状態か動きが重なっている）。無ければ保存してある値で描く</summary>
			bool hasShown = false;
			/// <summary>保存してある値に状態と動きを重ねた値（UIMotions::Compose が毎刻み作る）</summary>
			UIShown shown;
			/// <summary>この物から流している動き（対象は自分か子）</summary>
			std::vector<UIMotionPlaying> motions;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		/// <summary>アンカーのプリセットの格子（4×4）と、欄を決まった順に（親・アンカー・基準点・位置・大きさ・順・表示）</summary>
		void Inspect() override;
	};

	//=============================================================================
	// Image 部品
	//=============================================================================


	/// <summary>
	/// 四角に絵を貼る。`texture` は "engine:white1x1.png"（エンジンの素材）か、ゲームの resources からのパス。
	/// </summary>
	/// <remarks>
	/// 白の絵に `color` を掛ければ、ただの色の四角（パネル・ゲージ）になります。
	/// - `fill`: ゲージの塗り。`amount`（0〜1）だけ、`method`（horizontal / vertical）の向きに `origin`（left / right / top / bottom）から塗る。絵は潰さずに切る
	/// - `slice`: 9 スライス（絵の端からの画素）。伸ばしても角が崩れない枠。fill と一緒なら、縮んだ四角を 9 スライスで描く（丸い端のゲージ）
	/// </remarks>
	class ImageComponent : public IComponent {
	public:
		std::string texture = "engine:white1x1.png";
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		struct Fill {
			float amount = 1.0f;
			std::string method = "horizontal";
			std::string origin = "left";
		} fill;
		/// <summary>9 スライスの端（絵の画素。left, right, top, bottom）。全部 0 なら切らない</summary>
		MyMath::Vector4 slice = { 0.0f, 0.0f, 0.0f, 0.0f };
		bool HasSlice() const { return slice.x > 0.0f || slice.y > 0.0f || slice.z > 0.0f || slice.w > 0.0f; }

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// Label 部品
	//=============================================================================


	/// <summary>
	/// 文字。UIRect の `pivot` の点に、文字列のその点を合わせて置きます（pivot (1,0) なら右上揃え）。
	/// </summary>
	/// <remarks>
	/// - `font`: "engine:NotoSansJP"（エンジンの既定）か、ゲームの resources からの .ttf / .otf のパス。
	/// - `fontSize`: 基準の 1920x1080 での字の大きさ。実際の画面の大きさで描き直すので、にじまない。
	/// - `weight`: 太さ（400 Regular・500 Medium・700 Bold）。
	/// - `align`: 行の寄せ方（"left" / "center" / "right"）。UIRect が横に伸びていれば、四角の中の左・真ん中・右にも寄せる。
	/// - `verticalAlign`: UIRect が縦に伸びていれば、四角の中の上・真ん中・下に寄せる。伸びていない向きは、今までどおり pivot の点に合わせる。
	/// - `shadow`: 影のずれ（基準のピクセル）。`shadowColor` の a が 0 なら影なし。
	/// - C# からは `entity.SetText("...")` で書き換える。
	/// </remarks>
	class LabelComponent : public IComponent {
	public:
		std::string text;
		std::string font = "engine:NotoSansJP";
		float fontSize = 40.0f;
		int weight = 500;
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		std::string align = "left";
		/// <summary>縦の寄せ（top / middle / bottom）。UIRect が縦に伸びているときだけ使う</summary>
		std::string verticalAlign = "middle";
		MyMath::Vector2 shadow = { 2.0f, 2.0f };
		MyMath::Vector4 shadowColor = { 0.0f, 0.0f, 0.0f, 0.0f };

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// Button 部品
	//=============================================================================


	/// <summary>
	/// マウスで押せる四角。押して離すと、押した物から親へ順に、付いている C# の `OnUIAction(action, source)` が呼ばれます。
	/// </summary>
	/// <remarks>
	/// - `action`: 押したときの名前（"start" など）。JSON だけでボタンの意味を変えられる。
	/// - `normalColor` など: 同じエンティティの Image の色に掛ける色（normal / hover / pressed / disabled。Unity の Color Tint と同じ）。
	/// - `interactable`: false なら押せない（disabled の色）。
	/// - マウスで受けるのは再生中の Game ビューだけ（Debug ビューのマウスはエディタの物）。
	/// - パッド・キー: 選んでいる物（UISystem::focus）を選ぶ操作（Navigate）で隣のボタンへ動かし、決める操作（Submit）で押す。割り当ては UISystem::kInputMapPath。
	///   `selectFirst` の物は見えるようになった時点で選ぶ（何も選んでいなければ。C# の FocusUI でも選べる）。
	/// - 同じ物に UIStates があれば、色は掛けない（状態の見た目は UIStates で書く。両方掛かると二重になる）。
	/// </remarks>
	class ButtonComponent : public IComponent {
	public:
		std::string action;
		bool interactable = true;
		MyMath::Vector4 normalColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		MyMath::Vector4 hoverColor = { 0.96f, 0.96f, 0.96f, 1.0f };
		MyMath::Vector4 pressedColor = { 0.78f, 0.78f, 0.78f, 1.0f };
		MyMath::Vector4 disabledColor = { 0.78f, 0.78f, 0.78f, 0.5f };
		/// <summary>パッド・キーで選んでいる間の色</summary>
		MyMath::Vector4 selectedColor = { 0.96f, 0.96f, 0.96f, 1.0f };
		/// <summary>見えるようになったとき・選ぶ操作（Navigate）を入れたとき、何も選んでいなければこれを選ぶ（Unity の First Selected。メニューの最初のボタンに）</summary>
		bool selectFirst = false;

		enum class State { Normal, Hover, Pressed, Disabled, Selected };
		struct Runtime {
			State state = State::Normal;
			/// <summary>押し始めたのがこのボタンか（離したときに、同じボタンの上なら押したことにする）</summary>
			bool pressing = false;
		} runtime;

		/// <summary>今の状態の色</summary>
		const MyMath::Vector4& CurrentColor() const;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};
}
