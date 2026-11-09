#pragma once
#include "ECS/IComponent.h"
#include "Math/MyMath.h"
#include <string>

/// 画面の 2D（HUD・メニュー）の部品。**場所（UIRect）と中身（Image・Label）を分けます**（3D の Transform と MeshRenderer と同じ関係）。
///
/// 座標は**基準の 1920x1080 で書きます**。実際の画面の大きさには、高さを合わせて伸縮します（UISystem）。
/// 置き方は Unity の RectTransform と同じ（`anchorMin` / `anchorMax` で伸びる・`parent` の四角の中に置く）。docs/design/ui_editor.md

namespace EwanEngine {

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
	/// - 前の `anchor`（1点）は anchorMin = anchorMax として読む（保存は新しいキー）。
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
		int order = 0;
		bool visible = true;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		/// <summary>アンカーのプリセットの格子（4×4）と、欄を決まった順に（親・アンカー・基準点・位置・大きさ・順・表示）</summary>
		void Inspect() override;
	};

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

	/// <summary>
	/// マウスで押せる四角。押して離すと、押した物から親へ順に、付いている C# の `OnUIAction(action, source)` が呼ばれます。
	/// </summary>
	/// <remarks>
	/// - `action`: 押したときの名前（"start" など）。JSON だけでボタンの意味を変えられる。
	/// - `normalColor` など: 同じエンティティの Image の色に掛ける色（normal / hover / pressed / disabled。Unity の Color Tint と同じ）。
	/// - `interactable`: false なら押せない（disabled の色）。
	/// - 受けるのは再生中の Game ビューだけ（Debug ビューのマウスはエディタの物）。パッドとキーで選ぶのは、まだ無い（docs/design/ui_editor.md の ③）。
	/// </remarks>
	class ButtonComponent : public IComponent {
	public:
		std::string action;
		bool interactable = true;
		MyMath::Vector4 normalColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		MyMath::Vector4 hoverColor = { 0.96f, 0.96f, 0.96f, 1.0f };
		MyMath::Vector4 pressedColor = { 0.78f, 0.78f, 0.78f, 1.0f };
		MyMath::Vector4 disabledColor = { 0.78f, 0.78f, 0.78f, 0.5f };

		enum class State { Normal, Hover, Pressed, Disabled };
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
