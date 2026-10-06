#pragma once
#include "Math/MyMath.h"
#include <string>

/// <summary>
/// HUDの置き場所をまとめて持つ、調整用のデータ。
/// </summary>
/// <remarks>
/// **座標や大きさをコードに直接書かないでください。** ここに集めてあるのは、
/// 絵に合わせた位置合わせを ImGui で詰めて、そのままJSONへ書き出せるようにするためです
/// （`Battle Debug → HUD Layout → Save`）。銃口オフセットのように「合わせた値を手で
/// JSONへ書き戻す」作業が要らないようにしてあります。
///
/// 画面は1920x1080基準です。解像度を変えるなら、ここを相対値にするか、
/// 保存したJSONを解像度ごとに分けてください。
/// </remarks>

/// <summary>スプライト1枚の置き場所（左上とサイズ）</summary>
struct HudRect {
	MyMath::Vector2 position{ 0.0f, 0.0f };
	MyMath::Vector2 size{ 100.0f, 100.0f };
};

/// <summary>
/// ゲージの中身（動く帯）の置き場所。
/// </summary>
/// <remarks>
/// 枠は絵、中身は `ShapeDrawer` の四角です。EXVSのHUDは斜めに倒れているので、
/// 絵の傾きに合わせられるように skew（上辺のずれ）を持たせてあります。
/// </remarks>
struct HudBar {
	MyMath::Vector2 position{ 0.0f, 0.0f };
	MyMath::Vector2 size{ 200.0f, 20.0f };
	float skew = 0.0f;
};

/// <summary>
/// 数字シートの中の、1文字ぶんの切り出し位置（シート上のピクセル）。
/// </summary>
/// <remarks>
/// **等分割ではなく1文字ずつ持たせています。** 数字シートの字は幅が揃っておらず
/// （`1` は細く `4` は太い）、10等分すると隣の字を巻き込んで切ってしまうためです。
/// 高さを全字で揃えておくと、画面に並べたときにベースラインが揃います。
/// </remarks>
struct HudDigitCell {
	float x = 0.0f;
	float y = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
};

/// <summary>数字の置き場所</summary>
struct HudText {
	MyMath::Vector2 position{ 0.0f, 0.0f };
	/// <summary>字の高さ（ピクセル）</summary>
	float height = 40.0f;
	/// <summary>字の横幅 ÷ 高さ。数字シートのコマの縦横比に合わせます</summary>
	float aspect = 0.6f;
	/// <summary>字間。高さに対する比で持つので、大きさを変えても詰まり方が変わりません</summary>
	float spacing = 0.1f;
};

/// <summary>
/// HUD全体のレイアウト。
/// </summary>
struct HudLayout {
	// --- ロックオン ---
	/// <summary>ロック中の相手に重ねる枠の一辺</summary>
	float lockTargetSize = 190.0f;
	/// <summary>ロックしていない相手の枠の一辺</summary>
	float lockSubSize = 110.0f;
	/// <summary>
	/// ロックオン枠を相手の中心からどれだけずらすか（画面のピクセル。x:右 y:下）。
	/// </summary>
	/// <remarks>
	/// 枠を合わせる先は `Character::GetCenterPosition()`（機体のだいたい中心）ですが、
	/// 絵の中心と枠の見た目の中心が一致しているとは限らず、機体のどこに枠を置くと
	/// 収まりが良いかも絵次第です。**相手のHPの数字もこのずれに付いていきます**
	/// （枠の右上に置いているため）。
	/// </remarks>
	MyMath::Vector2 lockMarkerOffset{ 0.0f, 0.0f };
	// --- ミニマップ（レーダー） ---
	/// <summary>レーダーの外形。中心はこの矩形の中央です</summary>
	HudRect minimap{ { 40.0f, 40.0f }, { 280.0f, 280.0f } };
	/// <summary>
	/// レーダーの半径が表すワールド距離。
	/// </summary>
	/// <remarks>
	/// ここを縮めると身のまわりが細かく見え、広げると全体の配置が見えます。
	/// **1v多数では「背後に何体いるか」が読めることが最優先**なので、
	/// 戦場全体が収まる程度にしておいてください。
	/// </remarks>
	float minimapRange = 250.0f;
	/// <summary>縁からの余白。マーカーが枠にめり込まないように内側へ詰めます</summary>
	float minimapInset = 14.0f;
	/// <summary>自機マーカー（中心の三角形）の一辺</summary>
	float minimapSelfSize = 20.0f;
	/// <summary>敵マーカーの一辺</summary>
	float minimapEnemySize = 14.0f;
	/// <summary>
	/// 範囲外の相手を縁に貼り付けるか。
	/// </summary>
	/// <remarks>
	/// false にすると範囲外の相手は消えます。**消すと「どっちから来ているか」が
	/// 分からなくなる**ので、既定は貼り付けです（画面外マーカーが担っていた役割）。
	/// </remarks>
	bool minimapClampOutside = true;
	/// <summary>
	/// レーダーの上をカメラの向きに合わせるか。false なら機体の向き。
	/// </summary>
	/// <remarks>
	/// 既定がカメラなのは、**機体の向きが進行方向で決まる**ためです。
	/// 機体基準にするとBDやステップのたびにレーダーが回って読めなくなります。
	/// カメラ基準なら「画面の奥＝レーダーの上」で一致します。
	/// </remarks>
	bool minimapUseCameraYaw = true;

	// --- 自機の枠（絵） ---
	// 既定値は絵の中の枠・溝の位置を実測して合わせてあります（1080x600等の素材を0.55倍）。
	// 絵を描き直したら、ImGuiで詰めてから Save してください。
	HudRect hpConsole{ { 20.0f, 640.0f }, { 594.0f, 330.0f } };
	HudRect boostConsole{ { 20.0f, 930.0f }, { 594.0f, 165.0f } };
	HudRect weaponConsole{ { 1306.0f, 700.0f }, { 594.0f, 330.0f } };

	// --- ゲージの中身 ---
	/// <summary>HPの帯。HP枠の青い面の下半分に置いてあります</summary>
	HudBar hpBar{ { 176.0f, 872.0f }, { 392.0f, 44.0f }, 6.0f };
	/// <summary>ブーストの帯。ブースト枠の溝の中に置いてあります</summary>
	HudBar boostBar{ { 78.0f, 1014.0f }, { 492.0f, 18.0f }, 4.0f };
	/// <summary>ダウン値。専用の絵は無いので、HPの帯のすぐ下に細く置いています</summary>
	HudBar downBar{ { 176.0f, 922.0f }, { 392.0f, 10.0f }, 4.0f };

	// --- 自機のHPの数字（右揃え） ---
	HudText hpNumber{ { 566.0f, 760.0f }, 96.0f, 0.6f, 0.06f };

	// --- 武装 ---
	/// <summary>弾数の数字。右端の位置で持つので、桁が増えても右端が動きません</summary>
	HudText ammoNumber{ { 1780.0f, 828.0f }, 90.0f, 0.6f, 0.06f };
	/// <summary>「次の1発まで」のゲージ。1つ目の武装の位置</summary>
	HudBar ammoBar{ { 1560.0f, 925.0f }, { 220.0f, 10.0f }, 4.0f };
	/// <summary>
	/// 2つ目以降の武装をどれだけずらすか。
	/// </summary>
	/// <remarks>
	/// 縦積みだけでなく横並びにもできるように、縦横のずれで持ちます。
	///
	/// **枠の絵ごと下へ積みます。** 武装1つにつき `Weapon_Console.png` を1枚敷くので、
	/// ここのずれは「弾数の数字」「リロードのゲージ」「枠の絵」の3つに同じだけ効きます。
	///
	/// 既定値は素材（1080x600 を0.55倍で貼る）の実測から出しました。
	/// 1行が使う帯は明るい面 y245〜355 と、その下の溝の 〜435。
	/// レイアウト換算で約105なので、少し隙間を空けて 112 にしてあります。
	///
	/// **横へずらさないでください。** 枠の右側の広い面は武装アイコンの場所です。
	/// </remarks>
	MyMath::Vector2 ammoRowOffset{ 0.0f, 112.0f };
	/// <summary>弾数を何桁で出すか。桁を固定しないと並びが落ち着きません</summary>
	int ammoDigits = 2;

	// --- 操作説明 ---

	/// <summary>
	/// 右上のまとまり（格闘・ロック切替・ジャンプ・ステップ）。
	/// </summary>
	/// <remarks>
	/// 絵は1枚で、Xboxとキーボードで**差し替えるのは絵だけ**です。位置と大きさは共通なので、
	/// ここを片方に合わせて詰めればもう片方もそろいます。
	///
	/// **効くのは高さだけです。** 幅は絵の縦横比から出して、**右端を動かしません**
	/// （`controlGuideKeepAspect`）。
	///
	/// **字が読めるかどうかを決めるのは高さ**なので、そちらを残しています。
	/// 幅を残す形にしていたら、絵を横に広げたときに高さが縮んで字が小さくなりました。
	/// 横に広い絵を渡すと、右上に貼り付いたまま**左へ伸びます。**
	///
	/// `position.x + size.x`（＝右端）が守られる値です。既定の 1560+320 は
	/// 右の余白40で、上と合わせてミニマップ(40,40)と揃えてあります。
	/// </remarks>
	HudRect controlGuide{ { 1560.0f, 40.0f }, { 320.0f, 234.0f } };

	/// <summary>
	/// 操作説明の幅を、絵の縦横比から決めるか（右端は動かしません）。
	/// </summary>
	/// <remarks>
	/// **既定はtrueです。** falseにすると `controlGuide` の幅がそのまま効きますが、
	/// **絵を描き直して縦横が変わるたびに潰れます。**
	/// 実際、素材を 410x270 → 410x290 → 500x300 と描き直すたびに歪みました。
	/// </remarks>
	bool controlGuideKeepAspect = true;

	/// <summary>
	/// 武装の行に添えるボタンアイコン。**1行目の位置**です。
	/// </summary>
	/// <remarks>
	/// 2行目以降は弾数と同じ `ammoRowOffset` がかかります。行の間隔を変えたときに
	/// アイコンだけ取り残されないよう、ずれの元は1つにしてあります。
	///
	/// 素材は64x64の正方形なので、大きさも正方形にしておくと歪みません。
	///
	/// 既定値は**弾数の数字の中心**に合わせてあります（面の中心ではありません）。
	/// 面の中心に合わせると、数字より一段高く見えます。
	/// </remarks>
	HudRect weaponPrompt{ { 1310.0f, 686.0f }, { 56.0f, 56.0f } };

	/// <summary>
	/// 武装のアイコン。**1行目の位置**です。枠の絵の右側の広い面に収めます。
	/// </summary>
	/// <remarks>
	/// 2行目以降はボタンや弾数と同じ `ammoRowOffset` がかかります。
	///
	/// **効くのは幅だけです。** 高さは絵の縦横比から出します
	/// （操作説明と同じ理由。描き直して縦横が変わっても潰れません）。
	///
	/// 絵は機体ごとに違うので、パスは技表（`resources/actions/<機体名>.json` の `icon`）が持ちます。
	/// **弾数を持つ技にだけ出ます。**
	/// </remarks>
	HudRect weaponIcon{ { 1621.0f, 664.0f }, { 220.0f, 88.0f } };

	/// <summary>
	/// 操作説明を出すか（デバッグ用のスイッチ）。
	/// </summary>
	/// <remarks>
	/// 常時表示が既定です。撮影のときだけ消せるように残してあります。
	/// </remarks>
	bool showControlGuide = true;

	// --- HPの数字の減り方 ---
	/// <summary>
	/// 1フレームで詰める割合。差が大きいほど速く動きます。
	/// </summary>
	/// <remarks>
	/// **HPの数字だけに効きます。** 弾数は撃った瞬間に減っていないと数え間違えるので、
	/// こちらは即時のままです。
	///
	/// 1.0 にすると一気に変わります（演出なし）。
	/// </remarks>
	float hpCountRate = 0.18f;

	/// <summary>
	/// 1フレームに最低これだけは詰めます。
	/// </summary>
	/// <remarks>
	/// 割合だけだと残り数点のところで動きが止まって見えるので、下限を置いています。
	/// 単位はHPです。
	/// </remarks>
	float hpCountMinSpeed = 1.0f;

	// --- 相手のHP ---
	/// <summary>ロック中の相手のHPの字の高さ</summary>
	float enemyHpHeight = 30.0f;
	/// <summary>ロックしていない相手は何倍の大きさで出すか</summary>
	float enemyHpSubScale = 0.7f;
	/// <summary>ロック枠の右上からのずれ。x:右へ y:下へ</summary>
	MyMath::Vector2 enemyHpOffset{ 8.0f, -6.0f };

	// --- 数字シート ---
	/// <summary>
	/// 数字をスプライトシートから切り出すか。false なら組み込みの7セグメントで描きます。
	/// </summary>
	/// <remarks>
	/// シートがまだ用意できていないとき、または切り出しがずれていて画面が読めないときの
	/// 逃げ道です。切り替えても位置と大きさは同じものを使います。
	/// </remarks>
	bool useSpriteDigits = true;

	/// <summary>
	/// 1文字ずつの切り出し位置を使うか。false なら digitColumns × digitRows の等分割。
	/// </summary>
	/// <remarks>
	/// 今のシート（`resources/BattleHud/numbers.png`）は字ごとに幅が違うので true です。
	/// 等幅で書き出し直したなら false にして、列数・行数だけ合わせてください。
	/// </remarks>
	bool useDigitCells = true;

	/// <summary>数字シートの実寸（ピクセル）。digitCells をUVへ直すのに使います</summary>
	MyMath::Vector2 digitSheetSize{ 720.0f, 200.0f };

	/// <summary>
	/// 0〜9の切り出し位置。既定値は今のシートを実測したものです。
	/// </summary>
	/// <remarks>
	/// 高さは全字 20〜181 に収まっていたので、y と height は揃えてあります。
	/// シートを描き直したら、ここも測り直してください（`Battle Debug → HUD Layout → Numbers`）。
	/// </remarks>
	HudDigitCell digitCells[10] = {
		{  10.0f, 20.0f, 62.0f, 162.0f }, // 0
		{  82.0f, 20.0f, 39.0f, 162.0f }, // 1
		{ 136.0f, 20.0f, 63.0f, 162.0f }, // 2
		{ 212.0f, 20.0f, 63.0f, 162.0f }, // 3
		{ 284.0f, 20.0f, 68.0f, 162.0f }, // 4
		{ 362.0f, 20.0f, 61.0f, 162.0f }, // 5
		{ 435.0f, 20.0f, 61.0f, 162.0f }, // 6
		{ 505.0f, 20.0f, 59.0f, 162.0f }, // 7
		{ 572.0f, 20.0f, 62.0f, 162.0f }, // 8
		{ 645.0f, 20.0f, 61.0f, 162.0f }, // 9
	};

	/// <summary>等分割で切り出すときの列数（0が左上、そこから右へ 1,2,3...）</summary>
	int digitColumns = 10;
	/// <summary>等分割で切り出すときの行数。10列1行なら1</summary>
	int digitRows = 1;

	/// <summary>JSONから読み込みます。ファイルが無ければ false（既定値のまま）。</summary>
	static bool Load(HudLayout& out, const std::string& filePath);

	/// <summary>今の値をJSONへ書き出します。</summary>
	static bool Save(const HudLayout& layout, const std::string& filePath);

	/// <summary>調整用のImGuiを出します。</summary>
	void DrawImGui();
};
