#pragma once
#include <string>
#include <vector>

#include "UILayout.h"
#include "ECS/Entity.h"

namespace EwanEngine {
	class World;
}

/// UI パネルの操作の中身（ImGui に依存しない）。パネルのマウス操作と、窓口の ui.pick / ui.drag / ui.anchor / ui.create が同じ関数を使う。
///
/// 座標はすべて基準の画素（UILayout と同じ。縦 1080・左上が原点）。動かした結果は `UILayout::PlaceIn` で
/// アンカーと pivot を変えずに position と size へ戻す（伸びる向きは「アンカーの幅からの差」のまま）。
/// docs/design/ui_editor.md の「② UI パネル」。

namespace EwanEngine::UIEdit {

	//=============================================================================
	// つかんで動かす（Handle・Guide・DragOptions）
	//=============================================================================


	/// <summary>つかむ所。Move は四角の中、ほかは辺と角</summary>
	enum class Handle { Move, Left, Right, Top, Bottom, TopLeft, TopRight, BottomLeft, BottomRight };

	/// <summary>"move" / "left" / "top-left" など → Handle。知らない名前なら false</summary>
	bool HandleFromName(const std::string& name, Handle& out);

	/// <summary>吸い付いた線（スマートガイド）。vertical なら x = position の縦の線（from〜to は y）</summary>
	struct Guide {
		bool vertical = true;
		float position = 0.0f;
		float from = 0.0f;
		float to = 0.0f;
	};

	struct DragOptions {
		/// <summary>グリッドの間隔（0 なら使わない）。使うときはガイドより先</summary>
		float grid = 0.0f;
		/// <summary>親・兄弟の端と真ん中に吸い付く</summary>
		bool guides = true;
		/// <summary>吸い付く近さ（基準の画素）</summary>
		float threshold = 6.0f;
		/// <summary>角をつかんだとき、縦横比を保つ</summary>
		bool keepAspect = false;
	};

	/// <summary>
	/// つかみ始めの四角 `start` を、つかみ始めからの動き `delta` だけ動かす / 伸ばした四角にして、エンティティへ書く。吸い付いた線を返す
	/// </summary>
	std::vector<Guide> Drag(World& world, Entity& entity, const UILayout::Rect& start, Handle handle, const MyMath::Vector2& delta,
		const DragOptions& options, float rootWidth);

	//=============================================================================
	// 選ぶ
	//=============================================================================


	/// <summary>
	/// 点の下の、いちばん手前の見えている UI（描く順の後ろから）。`behind` を渡すと、それより奥の物（同じ点をもう一度クリックしたとき）。無ければ null
	/// </summary>
	Entity* Pick(World& world, const MyMath::Vector2& point, float rootWidth, EntityId behind = kInvalidEntity);

	//=============================================================================
	// アンカーのプリセット
	//=============================================================================


	/// <summary>
	/// アンカーのプリセット。横 x と縦 y は 0 = 左 / 上、1 = 真ん中、2 = 右 / 下、3 = 伸びる。
	/// `match` が false なら画面の上の四角はそのまま（アンカーだけ変える）。true なら pivot と位置も合わせる（点ならその点に、伸びるなら親いっぱいに）
	/// </summary>
	bool ApplyAnchorPreset(World& world, Entity& entity, int x, int y, bool match, float rootWidth);

	/// <summary>"left" / "center" / "right" / "stretch"（縦は "top" / "middle" / "bottom" / "stretch"）→ 0〜3。知らなければ -1</summary>
	int AnchorIndexFromName(const std::string& name, bool vertical);

	//=============================================================================
	// ひな形から作る（+ UI）
	//=============================================================================


	/// <summary>「+ UI」のひな形。作ったエンティティ（親が先）を返す。parent が UI ならその子、そうでなければ画面の真ん中</summary>
	enum class Template { Panel, Image, Text, Button, Gauge };
	bool TemplateFromName(const std::string& name, Template& out);
	std::vector<Entity*> Create(World& world, Template kind, Entity* parent);
}
