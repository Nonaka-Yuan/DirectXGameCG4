#pragma once
#include "ECS/IComponent.h"
#include "Math/MyMath.h"
#include <string>

/// 画面の 2D（HUD・メニュー）の部品。**場所（UIRect）と中身（Image・Label）を分けます**（3D の Transform と MeshRenderer と同じ関係）。
///
/// 座標は**基準の 1920x1080 で書きます**。実際の画面の大きさには、高さを合わせて伸縮します（UISystem）。
/// `anchor` で画面のどこを起点にするかを選ぶので、横に広い画面でも、右上に置いたものは右上に残ります。

namespace EwanEngine {

	/// <summary>
	/// 画面の上の四角。Image・Label はこれを見て描く場所を決めます。
	/// </summary>
	/// <remarks>
	/// - `anchor`: 画面のどこを起点にするか（(0,0) 左上・(1,0) 右上・(0.5,0.5) 真ん中・(0.5,1) 下の真ん中）。
	/// - `position`: 起点からのずれ（基準の 1920x1080 のピクセル。右・下が正）。
	/// - `pivot`: 自分の四角のどこを、その位置に合わせるか（(1,0) なら右上の角）。
	/// - `size`: 四角の大きさ（Image が使う。Label は文字の大きさで決まるので使わない）。
	/// - `order`: 描く順（大きいほど手前）。同じなら作った順。
	/// </remarks>
	class UIRectComponent : public IComponent {
	public:
		MyMath::Vector2 anchor = { 0.0f, 0.0f };
		MyMath::Vector2 position = { 0.0f, 0.0f };
		MyMath::Vector2 size = { 100.0f, 100.0f };
		MyMath::Vector2 pivot = { 0.0f, 0.0f };
		int order = 0;
		bool visible = true;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	/// <summary>
	/// 四角に絵を貼る。`texture` は "engine:white1x1.png"（エンジンの素材）か、ゲームの resources からのパス。
	/// </summary>
	/// <remarks>白の絵に `color` を掛ければ、ただの色の四角（パネル・ゲージ）になります。</remarks>
	class ImageComponent : public IComponent {
	public:
		std::string texture = "engine:white1x1.png";
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };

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
	/// - `align`: 複数行のときの行の寄せ方（"left" / "center" / "right"）。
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
		MyMath::Vector2 shadow = { 2.0f, 2.0f };
		MyMath::Vector4 shadowColor = { 0.0f, 0.0f, 0.0f, 0.0f };

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};
}
