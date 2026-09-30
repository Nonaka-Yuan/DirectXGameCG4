#pragma once
#include "SceneUi.h"
#include "TitleStage.h"
#include <string>

/// <summary>
/// タイトルと結果の画面に置くものの位置と絵。
/// </summary>
/// <remarks>
/// **素材のパスは全部空で始まります。** 空のあいだは白い矩形が出るので、
/// 位置と大きさだけ先に詰められます。絵ができたらパスを書けば差し替わります
/// （`Battle Debug → Scene Layout` からその場で書き換えて `Save` できます）。
///
/// 座標は HUD と同じ **1920x1080 決め打ち**です。
/// </remarks>
struct SceneLayout {
	// --- タイトル ---
	/// <summary>
	/// タイトルに映す3Dの絵（`.glb`）の置き方と画角。
	/// </summary>
	/// <remarks>
	/// **空は絵の有無に関係なく出ます**（戦闘と同じスカイボックス）。
	/// `.glb` が無ければ、空だけを背にしてロゴが出ます。
	/// </remarks>
	TitleStageParams titleStage;

	// --- タイトルから戦闘へ移るときの演出 ---
	/// <summary>
	/// 決定してから暗くなっていく幕。**画面いっぱい。**
	/// </summary>
	/// <remarks>
	/// ここに書いてあるアルファが**暗さの行き先**で、そこまで `transitionFadeFrames` かけて寄せます。
	/// **1.0にしておくと真っ暗になり、次の「扉が開く」に繋がります**
	/// （扉は閉じた状態＝真っ黒から始まるので、境目が見えません）。
	/// </remarks>
	SceneRect transitionVeil{ { 0.0f, 0.0f }, { 1920.0f, 1080.0f }, "", { 0.0f, 0.0f, 0.0f, 1.0f } };

	/// <summary>暗くなり切るまでのフレーム数。**このあいだ入力は効きません**</summary>
	int transitionFadeFrames = 36;

	/// <summary>
	/// コックピットの扉。**片方ぶん（画面幅 x 高さの半分）**です。
	/// </summary>
	/// <remarks>
	/// **上下に2枚**置いて、真ん中から上下へ開きます（モニターが開く形）。
	/// **`size.y` が開く距離になります**（半分＝540なら、それぞれ540ずつ外へ動きます）。
	///
	/// `texture` を指定すると**上下とも同じ絵**になります。上下で違う絵にしたいときは
	/// 枠を2つに分けてください（今は真っ黒で足りているので1つです）。
	/// </remarks>
	SceneRect battleDoor{ { 0.0f, 0.0f }, { 1920.0f, 540.0f }, "", { 0.0f, 0.0f, 0.0f, 1.0f } };

	/// <summary>
	/// 扉が開き切るまでのフレーム数。0で演出なし。
	/// </summary>
	/// <remarks>
	/// **戦場はこのあいだも動いています。** 止めると、開いた瞬間に敵が瞬間移動して見えます。
	/// </remarks>
	int battleDoorFrames = 48;

	/// <summary>タイトルのロゴ</summary>
	SceneRect titleLogo{ { 460.0f, 220.0f }, { 1000.0f, 240.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f } };

	/// <summary>「なにか押してください」。メニューを開く前だけ出ます</summary>
	SceneRect titlePrompt{ { 710.0f, 780.0f }, { 500.0f, 140.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f } };

	// --- 結果 ---
	/// <summary>クリアの見出し</summary>
	SceneRect resultClear{ { 700.0f, 140.0f }, { 520.0f, 322.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f } };

	/// <summary>失敗の見出し</summary>
	SceneRect resultFailed{ { 700.0f, 140.0f }, { 520.0f, 322.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f } };

	/// <summary>
	/// 決着した瞬間から、だんだん濃くなる幕。勝ちでも負けでも出ます。
	/// </summary>
	/// <remarks>
	/// **戦場を落ち着かせて、見出しとメニューを浮かせるためのものです。**
	/// ここに書いてあるアルファが**濃さの行き先**で、そこまで `resultVeilFrames` かけて寄せます。
	/// 真っ黒にはしません（戦場が見えなくなると、何が起きて負けたのか分からなくなります）。
	///
	/// HUDも一緒に沈みます（戦場の描画に含まれているため）。
	/// **アルファを0にすると幕そのものが出ません。**
	/// </remarks>
	SceneRect resultVeil{ { 0.0f, 0.0f }, { 1920.0f, 1080.0f }, "", { 0.0f, 0.0f, 0.05f, 0.55f } };

	/// <summary>
	/// 幕が濃さの行き先まで届くフレーム数。
	/// </summary>
	/// <remarks>
	/// **`resultSettleFrames` と同じにしておくと、メニューが出る瞬間に暗転が終わります。**
	/// 長くすると、メニューが出た後もしばらく沈み続けます（`ResultMenu` へ跨いで数え続けます）。
	/// 0にすると決着した瞬間にいきなり濃くなります。
	/// </remarks>
	int resultVeilFrames = 90;

	// --- ポーズ ---
	/// <summary>
	/// 戦場を覆う幕。**メニューを読みやすくするためのものです。**
	/// </summary>
	/// <remarks>
	/// 既定は画面いっぱいの半透明の黒。素材を貼るなら透過付きにしてください。
	/// </remarks>
	SceneRect pauseVeil{ { 0.0f, 0.0f }, { 1920.0f, 1080.0f }, "", { 0.0f, 0.0f, 0.05f, 0.6f } };

	/// <summary>ポーズの見出し</summary>
	SceneRect pauseBanner{ { 720.0f, 240.0f }, { 480.0f, 130.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f } };

	// --- メニュー（タイトルと結果で共通の並べ方） ---
	/// <summary>1つ目の項目。2つ目以降は `menuRowOffset` ずつずれます</summary>
	SceneRect menuItem{ { 740.0f, 520.0f }, { 440.0f, 120.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f } };

	/// <summary>項目ごとのずれ。縦積みなら y だけ入れます</summary>
	MyMath::Vector2 menuRowOffset{ 0.0f, 140.0f };

	/// <summary>
	/// 選ばれている項目の色。
	/// </summary>
	/// <remarks>
	/// 絵を項目ごとに分けるまでは、**これが唯一の「どれを選んでいるか」の手がかり**です。
	/// 選んでいないほうを暗くして差を作ります。
	/// </remarks>
	MyMath::Vector4 menuSelectedColor{ 1.0f, 1.0f, 1.0f, 1.0f };
	MyMath::Vector4 menuNormalColor{ 0.45f, 0.52f, 0.62f, 0.75f };

	// --- メニューが開くときの演出 ---
	/// <summary>
	/// 1項目が開き切るまでのフレーム数。**0で演出なし**（今までどおり出た瞬間から全開）。
	/// </summary>
	/// <remarks>
	/// 中心を動かさずに横へ広げます。**位置とロゴは動かしません。**
	/// `SceneRect` の `size` と `position` を書き換えているだけなので、
	/// スプライトもレイアウトも触っていません。
	/// </remarks>
	int menuOpenFrames = 9;

	/// <summary>
	/// 項目ごとにずらすフレーム数。
	/// </summary>
	/// <remarks>
	/// 0だと3つ同時に開いて1枚の板に見えます。**ずらすほど「順に開く」に見えます。**
	/// 全部が開き切るまでは `menuOpenFrames + ずれ x (項目数-1)` かかるので、
	/// 大きくしすぎると決定できるまで待たされているように感じます。
	/// </remarks>
	int menuOpenDelayFrames = 4;

	/// <summary>
	/// 行き過ぎる量。**0でぴったり止まります**（素直な減速だけ）。
	/// </summary>
	/// <remarks>
	/// 一度だけ全開より広がってから戻ります。勢いはここで作ります。
	/// 大きくすると隣の項目と重なるので、`menuRowOffset` と相談してください。
	/// </remarks>
	float menuOpenOvershoot = 1.1f;

	/// <summary>
	/// 高さも一緒に開く割合。**0なら横だけ**（シャッターのような開き方）。
	/// </summary>
	/// <remarks>
	/// 1にすると縦横とも同じ比で開くので、点から膨らむ形になります。
	/// 字は横に長いので、**横だけのほうが読み始めるのが早い**です。
	/// </remarks>
	float menuOpenHeightRate = 0.0f;

	/// <summary>
	/// 項目ごとの絵。空なら `menuItem` の絵（＝白い矩形）を使います。
	/// </summary>
	/// <remarks>
	/// 並びは各シーンの項目の順です。
	/// タイトル: ゲームスタート / プラクティス / やめる
	/// 結果: 再プレイ / タイトルへ
	/// </remarks>
	std::string titleMenuTextures[3];
	std::string resultMenuTextures[2];

	/// <summary>ポーズ: 再開 / タイトルへ</summary>
	std::string pauseMenuTextures[2];

	// --- 決定ボタンの案内 ---
	/// <summary>
	/// 右下に出す「決定」の案内。**メニューのある3画面で共通**です
	/// （タイトルのメニュー・ポーズ・結果）。
	/// </summary>
	/// <remarks>
	/// **`keepAspect` を立ててあります。** キーボードとパッドで素材の比が違う
	/// （220x100 と 200x100）ので、大きさを共有すると片方が潰れます。
	/// 幅だけがここで効いて、高さは絵から出ます。
	///
	/// 「何か押してください」の出ているタイトルの最初の画面には出しません。
	/// **あそこはまだ選ぶものが無い**ので、決定の案内は嘘になります。
	/// </remarks>
	SceneRect decideGuide{ { 1620.0f, 930.0f }, { 260.0f, 118.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f }, true };

	/// <summary>
	/// 決定ボタンの絵。**[0] キーボード / [1] パッド。**
	/// </summary>
	/// <remarks>
	/// 最後に触ったデバイスで切り替わります（`SceneMenu::UsesGamepad`）。
	/// **HUDの操作説明と同じ考え方**で、UIには入力を読ませず、
	/// 「最後にどちらを触ったか」だけを見ています。
	/// </remarks>
	std::string decideTextures[2];

	// --- 間 ---
	/// <summary>
	/// 決着してから操作を受け付けるまでのフレーム数。
	/// </summary>
	/// <remarks>
	/// このあいだは戦場が動き続けます（爆発を見せるため）。
	/// 過ぎると**戦場が止まって**メニューが出ます。
	/// </remarks>
	int resultSettleFrames = 90;

	/// <summary>読み込み。ファイルが無ければ既定値のまま（起動はできます）</summary>
	static bool Load(SceneLayout& out, const std::string& filePath);
	static bool Save(const SceneLayout& layout, const std::string& filePath);

	void DrawImGui();
};
