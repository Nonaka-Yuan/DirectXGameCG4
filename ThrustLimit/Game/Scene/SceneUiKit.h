#pragma once
#include "SceneLayout.h"
#include "SceneUi.h"
#include <array>
#include <string>

/// <summary>
/// 開き具合（0で閉じ切り、1で全開）。
/// </summary>
/// <remarks>
/// 減速しながら開いて、`overshoot` のぶんだけ一度行き過ぎてから戻ります
/// （いわゆる easeOutBack）。**0を渡すと行き過ぎなしの素直な減速**になります。
///
/// フレームは60fps基準の整数のまま受け取ります。秒に落とすのは
/// この中の割り算1回だけです。
/// </remarks>
float OpenRate(int frame, int frames, float overshoot);

/// <summary>
/// ポーズを開きたい入力があったか（`Esc` / パッドの `Start`）。
/// </summary>
/// <remarks>
/// **押した瞬間だけ拾います。** 押しっぱなしだと開いた瞬間に閉じます。
/// </remarks>
bool IsPausePressed();

/// <summary>
/// タイトル・ポーズ・結果・遷移で共用する画面の部品。
/// </summary>
/// <remarks>
/// **シーンごとに持たず、共有の置き場所（`GameContext`）に1組だけ置きます。**
/// 決定ボタンの絵をキーボード用とパッド用で出し分けるため、「最後に触ったデバイス」を
/// 画面をまたいで覚えておく必要があるからです（`SceneMenu` が持っています）。
///
/// 同時に2つの画面が同じ部品を描くことはありません
/// （ポーズの下で描かれる戦闘は、これを使いません）。
/// </remarks>
struct SceneUiKit {
	void Initialize();

	/// <summary>
	/// メニューの項目を並べます（位置と色だけ。絵は呼ぶ側が渡す）。
	/// </summary>
	/// <param name="frame">この画面に入ってからのフレーム。項目が順に開いて見えるのに使います</param>
	/// <remarks>右下の「決定」の案内もここで一緒に置きます（メニューのある画面にだけ出すため）。</remarks>
	void ApplyMenu(const SceneLayout& layout, const std::string* textures, int count, int frame);

	/// <summary>並べた項目と「決定」の案内を描きます。`Sprite::PreDraw` の後で呼んでください</summary>
	void DrawMenu();

	SceneMenu menu;

	/// <summary>タイトルのロゴ／ポーズの見出し／結果の見出しに使い回す1枚</summary>
	SceneSprite banner;
	/// <summary>「なにか押してください」</summary>
	SceneSprite prompt;
	/// <summary>ポーズ・結果で戦場を覆う幕。メニューを読みやすくするため</summary>
	SceneSprite veil;
	/// <summary>右下の「決定」の案内。メニューのある3画面で共通</summary>
	SceneSprite decideGuide;
	/// <summary>タイトルから戦闘へ移るときの暗転の幕</summary>
	SceneSprite transitionVeil;
	/// <summary>コックピットの扉。**左右で1枚ずつ**（1枚を使い回すと片側にしか出ません）</summary>
	std::array<SceneSprite, 2> battleDoors;
	/// <summary>メニューの項目。**1項目につき1枚**（1枚を使い回すと最後の位置に集まります）</summary>
	std::array<SceneSprite, 3> menuItems;

	/// <summary>ApplyMenu で並べた項目の数</summary>
	int menuItemCount = 0;
	/// <summary>決定の案内を描くか。絵が無ければ描きません</summary>
	bool drawsDecideGuide = false;
};
