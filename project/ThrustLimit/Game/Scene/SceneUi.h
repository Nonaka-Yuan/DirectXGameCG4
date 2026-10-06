#pragma once
#include "EwanEngine.h"
#include <memory>
#include <string>
#include <vector>

/// <summary>
/// シーンのUIで使う矩形。位置と大きさ、それに貼る絵。
/// </summary>
/// <remarks>
/// **`texture` が空なら白い矩形が出ます。** 素材がまだ無いあいだの「仮のスプライト」で、
/// パスを書き込めばそのまま絵に差し替わります（`Sprite` も座標も作り直しません）。
///
/// 素材を用意したら `resources/Scene/layout.json` にパスを書いてください。
/// **存在しないパスを書いても落ちません**（白い矩形に戻ります）。
/// </remarks>
struct SceneRect {
	MyMath::Vector2 position{ 0.0f, 0.0f };
	MyMath::Vector2 size{ 400.0f, 120.0f };

	/// <summary>貼る絵。空なら白い矩形（仮）</summary>
	std::string texture;

	/// <summary>色。仮の矩形を見分けるのにも使います</summary>
	MyMath::Vector4 color{ 1.0f, 1.0f, 1.0f, 1.0f };

	/// <summary>
	/// 高さを絵の縦横比から決めるか。**trueなら `size` は幅だけが効きます。**
	/// </summary>
	/// <remarks>
	/// **絵を差し替えるたびに潰れるのを防ぐためのものです。**
	/// 置く大きさは呼ぶ側が決めるものですが、比だけは絵が持っています。
	///
	/// キーボードとパッドで1枚ずつ用意した素材のように、**同じ枠に比の違う絵を出すとき**に効きます
	/// （HUDの操作説明でこれを踏みました。詳しくは `HudLayout::controlGuideKeepAspect`）。
	/// 既定はfalseなので、今までの枠は何も変わりません。
	/// </remarks>
	bool keepAspect = false;
};

/// <summary>
/// 位置と絵を差し替えられる1枚のスプライト。
/// </summary>
/// <remarks>
/// 素材が無いあいだは白い矩形として出ます。**絵ができたらパスを書くだけ**で、
/// コードもレイアウトも触らずに差し替わります。
/// </remarks>
class SceneSprite {
public:
	void Initialize();

	/// <summary>位置・大きさ・絵を反映します。毎フレーム呼んで構いません。</summary>
	void Apply(const SceneRect& rect);

	void Draw();

private:
	std::unique_ptr<EwanEngine::Sprite> sprite_;
	uint32_t handle_ = 0;

	/// <summary>今読み込んでいる絵のパス。同じものを毎フレーム読み直さないため</summary>
	std::string loadedTexture_;
};

/// <summary>
/// 上下で選んで決定する、縦並びのメニュー。
/// </summary>
/// <remarks>
/// **入力は `Input` を直接読みます。** `PlayerController` を経由させないでください。
/// あれは機体を動かすための変換なので、UIに使うと「射撃ボタンで決定」のような紐付けが
/// 機体側の都合に引きずられます。
///
/// キーボードとパッドの両方を見ます。押した瞬間だけを拾うので、押しっぱなしでは進みません。
/// </remarks>
class SceneMenu {
public:
	/// <summary>項目を作り直します。カーソルは先頭に戻ります。</summary>
	void SetItemCount(int count);

	/// <summary>
	/// 1フレーム進めます。
	/// </summary>
	/// <returns>決定されたら選ばれている項目の番号。決定されていなければ -1</returns>
	int Update();

	int GetCursor() const { return cursor_; }
	int GetItemCount() const { return itemCount_; }

	/// <summary>この項目が選ばれているか。表示の強調に使います。</summary>
	bool IsSelected(int index) const { return index == cursor_; }

	/// <summary>
	/// 何かボタンが押されたか（タイトルの「押してください」に使います）。
	/// </summary>
	/// <remarks>
	/// 方向は含みません。方向で始まると、押しっぱなしのまま次の画面へ抜けてしまいます。
	/// </remarks>
	bool IsAnyButtonPressed();

	/// <summary>
	/// 最後に触ったのがパッドか。**決定ボタンの絵を出し分けるのに使います。**
	/// </summary>
	/// <remarks>
	/// 入力を見ている場所がここしか無いので、ここで覚えます。
	/// **画面をまたいで残ります**（`SetItemCount` でも消しません）。
	/// キーボードとパッドを持ち替えても、次に何か押した時点で追いつきます。
	/// </remarks>
	bool UsesGamepad() const { return usesGamepad_; }

private:
	/// <summary>方向の押した瞬間を拾います。押しっぱなしでは進みません。</summary>
	int ReadVertical();

	int itemCount_ = 0;
	int cursor_ = 0;

	/// <summary>前フレームに方向が入っていたか。押しっぱなしを弾くため</summary>
	bool wasVerticalHeld_ = false;

	/// <summary>最後に触ったのがパッドか。決定ボタンの絵の出し分けに使う</summary>
	bool usesGamepad_ = false;
};
