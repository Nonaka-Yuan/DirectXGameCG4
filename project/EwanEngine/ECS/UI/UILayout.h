#pragma once
#include <string>
#include <vector>

#include "Math/MyMath.h"

namespace EwanEngine {
	class World;
	class Entity;
	class UIRectComponent;
}

/// UIRect の四角を、親の四角から解く（Unity の RectTransform と同じ式）。描画にも GPU にも依存しない。
///
/// 座標は**基準の画素**（縦はいつも 1080、横は画面の縦横比で決まる。左上が原点・下が +Y）。
/// 描くときは UISystem が「画面の高さ / 1080」を掛ける。docs/design/ui_editor.md の「① 置き方」。

namespace EwanEngine::UILayout {

	/// <summary>基準の高さ（縦はいつもこの高さとして書く）</summary>
	constexpr float kReferenceHeight = 1080.0f;

	//=============================================================================
	// 基準の画素の四角（Rect）
	//=============================================================================


	/// <summary>基準の画素の四角（左上の角と大きさ）</summary>
	struct Rect {
		MyMath::Vector2 min = { 0.0f, 0.0f };
		MyMath::Vector2 size = { 0.0f, 0.0f };
	};

	//=============================================================================
	// 解いた UI（Node）
	//=============================================================================


	/// <summary>解いた UI 1つ</summary>
	struct Node {
		Entity* entity = nullptr;
		UIRectComponent* rect = nullptr;
		/// <summary>画面の上の四角（親と自分の拡大を当てた後）</summary>
		Rect resolved;
		/// <summary>拡大を当てる前の、親の中での四角（PlaceIn と同じ考え方の四角）</summary>
		Rect layout;
		/// <summary>使った基準点（見た目の値なら状態で変わる）</summary>
		MyMath::Vector2 pivot = { 0.0f, 0.0f };
		/// <summary>自分と親・祖先の拡大を掛けた物（字の大きさ・9 スライスの端に掛ける）</summary>
		MyMath::Vector2 scale = { 1.0f, 1.0f };
		/// <summary>自分と親・祖先の不透明度を掛けた物</summary>
		float opacity = 1.0f;
		/// <summary>自分と親・祖先が全部 visible か</summary>
		bool visible = true;
		/// <summary>親の名前が書いてあるのに、その UI が見つからない（画面を親として解いた）</summary>
		bool parentMissing = false;
		/// <summary>根からの深さ（根が 0）</summary>
		int depth = 0;
	};

	//=============================================================================
	// 四角を解く・置く
	//=============================================================================


	/// <summary>
	/// 全部の UIRect を解く。並びは**描く順**（親の次にその子。兄弟は order の小さい順、同じなら World に入った順）。
	/// </summary>
	/// <param name="rootWidth">画面（根の親）の横幅（基準の画素）。縦は kReferenceHeight</param>
	/// <param name="shown">true なら見た目の値（UIStates を重ねた値）で解く。描くとき・窓口の shown。当たりとエディタの操作は false（保存してある値）</param>
	std::vector<Node> Resolve(World& world, float rootWidth, bool shown = false);

	/// <summary>今のウィンドウの縦横比での、根の横幅（= 画面の幅 ÷ (画面の高さ / 1080)）</summary>
	float RootWidthForScreen();

	/// <summary>親の四角の中で、自分の四角を解く</summary>
	Rect ResolveIn(const Rect& parent, const UIRectComponent& rect);

	/// <summary>
	/// 親の四角の中で `desired` の四角になるよう、`position` と `size` を決める（アンカーと pivot はそのまま）。親を変えても画面の上の四角を保つのに使う
	/// </summary>
	void PlaceIn(const Rect& parent, const Rect& desired, UIRectComponent& rect);

	/// <summary>
	/// ゲージの塗り（Image.fill）を当てた四角と、絵のどこを使うか（0〜1 の UV の始まりと大きさ）。
	/// `method` は "horizontal" / "vertical"、`origin` は "left" / "right"（横）・"top" / "bottom"（縦）。知らない名前なら false（塗りなしの形を返す）
	/// </summary>
	bool ApplyFill(const Rect& rect, float amount, const std::string& method, const std::string& origin,
		Rect& outRect, MyMath::Vector2& uvBase, MyMath::Vector2& uvSize);

	/// <summary>`entity` の今の四角（見つからなければ false）。rootWidth は Resolve と同じ</summary>
	bool Find(World& world, const Entity& entity, float rootWidth, Rect& out, Rect* parentOut = nullptr);
}
