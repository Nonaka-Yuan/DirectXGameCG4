#pragma once
#include "Game/Battle/HitReaction.h"
#include "Math/MyMath.h"
#include <string>
#include <vector>

/// <summary>
/// 技を出す入力の種類。
/// </summary>
enum class ActionInput {
	Shot,     ///< メイン射撃
	Sub,      ///< サブ射撃
	Melee,    ///< 格闘
	Special,  ///< 特殊射撃
};

/// <summary>
/// ActionInput を端から回すための一覧。
/// </summary>
/// <remarks>
/// HUDの弾数表示のように「持っている武装を全部並べる」側が使います。
/// ここに並べた順がそのまま表示順になるので、射撃系を先に置いています。
/// **ActionInput を増やしたらここにも足してください。**
/// </remarks>
inline constexpr ActionInput kAllActionInputs[] = {
	ActionInput::Shot,
	ActionInput::Sub,
	ActionInput::Special,
	ActionInput::Melee,
};

/// <summary>
/// 弾数の回復方式。
/// </summary>
enum class ReloadType {
	/// <summary>常時リロード。撃っていなくても一定間隔で1発ずつ戻る</summary>
	Constant,
	/// <summary>マガジン式。撃ち切ってからまとめて全弾戻る</summary>
	Magazine,
};

/// <summary>
/// 技をキャンセルして出せる移動行動。
/// </summary>
/// <remarks>
/// ここに並ぶのは移動系だけです。「技→技」のキャンセル（射撃から格闘へ、など）は
/// 機体ごとに増える一方なので enum では持てません。ActionData::cancelActions に
/// 技名で書いてください。
/// </remarks>
enum class CancelTarget {
	Step,
	BoostDash,
};

/// <summary>
/// ビームの外側に重ねる、太くて暗い筒。
/// </summary>
/// <remarks>
/// **縁のぼかしはテクスチャでは作れません。** 中空のシリンダーを加算合成で描くと、
/// どのピクセルも表と裏の2枚ぶんになって明るさが揃うので、
/// 「縁がぼけた光の筒」ではなく、のっぺりした帯になります。
///
/// そこで、細く明るい芯の外側に**太くて暗い筒をもう1本重ねて形で作ります**。
/// 弾1発につきシリンダーが2本になりますが、増えるのは描画だけで当たり判定は変わりません。
/// </remarks>
struct BeamHaloSpec {
	/// <summary>芯の半径に対する倍率。0以下ならハローを出しません</summary>
	float radiusScale = 0.0f;

	/// <summary>
	/// 芯の色に対する明るさ。
	/// </summary>
	/// <remarks>
	/// 加算合成なので、ここを上げすぎると芯との差が消えてただ太いだけになります。
	/// 0.2〜0.4くらいが「外側がぼけて見える」範囲です。
	/// </remarks>
	float brightness = 0.35f;

	/// <summary>
	/// ハロー自身の色。書かなければ芯の色を `brightness` で暗くしたものになります。
	/// </summary>
	/// <remarks>
	/// **ビームらしさはここで決まります。** 芯を白く、ハローに機体の色を持たせると
	/// 「白熱した芯のまわりに色の光がある」形になります。
	/// 芯とハローを同じ色にすると、ただ太いだけの筒に見えます。
	///
	/// 負の値なら「指定なし」の扱いです（色に負は無いので番兵に使えます）。
	/// </remarks>
	MyMath::Vector3 color = { -1.0f, -1.0f, -1.0f };

	/// <summary>テクスチャ。空なら芯と同じものを使います</summary>
	std::string texture;
};

/// <summary>
/// 弾の見た目（ビーム）。
/// </summary>
/// <remarks>
/// **武装ごとに変わるので技データに置いています。** 機体ごとではありません
/// （同じ機体でもメインとサブで色も太さも違うため）。
///
/// 描画は `Primitive` のシリンダーです。高さ1・半径1で作ったものを
/// 軸ごとのスケールで伸ばすので、ここの値は**そのままワールドの長さと太さ**です。
/// </remarks>
struct BeamSpec {
	/// <summary>ビームの長さ。0以下なら弾の見た目を出しません（球のまま）</summary>
	float length = 0.0f;
	/// <summary>ビームの太さ（半径）</summary>
	float radius = 0.25f;

	/// <summary>色。加算合成なので明るいほど強く出ます</summary>
	MyMath::Vector3 color = { 0.45f, 0.80f, 1.00f };

	/// <summary>
	/// 軸方向のUVスクロール速度（1秒あたり）。
	/// </summary>
	/// <remarks>
	/// 負で「進行方向へ流れる」向きになります（Vが上0〜下1のため）。
	/// 0にすると模様が止まって棒に見えます。
	/// </remarks>
	float scrollSpeed = -4.0f;

	/// <summary>テクスチャ。空なら既定のビームテクスチャを使います</summary>
	std::string texture;

	/// <summary>外側に重ねる薄い筒。縁のぼかしはこれで作ります</summary>
	BeamHaloSpec halo;
};

/// <summary>
/// 発射される弾のパラメータ。
/// </summary>
struct BulletSpec {
	/// <summary>
	/// 撃ったときに鳴らす音の id（`resources/sound/sounds.json` のキー）。空なら鳴りません。
	/// </summary>
	/// <remarks>
	/// **弾に持たせているのは、`BulletManager::Fire` が全部の射撃の合流点だから**です
	/// （銃口フラッシュと同じ場所）。ビームとマシンガンで音が違うのは機体の違いなので、
	/// コードではなく技表に置きます。
	/// </remarks>
	std::string sound;

	/// <summary>1フレームあたりの進行距離</summary>
	float speed = 3.5f;
	/// <summary>寿命。これを過ぎると消える</summary>
	int lifeFrames = 120;
	/// <summary>当たり判定の半径（M3で使用。M2では描画サイズにのみ影響）</summary>
	float radius = 0.8f;
	/// <summary>機体ローカルでの発射位置。x:右 y:上 z:前</summary>
	MyMath::Vector3 muzzleOffset = { 0.0f, 4.0f, 1.5f };
	/// <summary>1フレームあたり進行方向を目標へ寄せる率。0で完全な直進</summary>
	float homing = 0.02f;

	/// <summary>
	/// 1回の技で撃つ発数。1なら発生フレームに1発だけ。
	/// </summary>
	/// <remarks>
	/// 2以上にすると `burstInterval` フレーム間隔で連射します。1発目は今までどおり
	/// 発生（startup）フレームちょうどです。
	///
	/// **弾数（ammo）は技1回につき1消費のままです。** 「3点バーストを8回撃てる」が
	/// 素直な読み方で、連射のたびに減らすと弾数と発数の2つを睨む必要が出てきます。
	/// </remarks>
	int burstCount = 1;

	/// <summary>
	/// 連射の間隔フレーム。`burstCount` が2以上のときだけ意味を持ちます。
	/// </summary>
	/// <remarks>
	/// **持続（active）フレームが連射を撃ち切る長さより短いと、残りは出ません。**
	/// 必要な長さは `(burstCount - 1) * burstInterval` です。
	/// ActionTable が読み込み時に足りているか検査して警告を出します。
	/// </remarks>
	int burstInterval = 6;

	/// <summary>
	/// 押しっぱなしで撃ち続けられる上限フレーム数。0なら従来どおり（押した回数で決まる）。
	/// </summary>
	/// <remarks>
	/// **マシンガンのような「トリガーを引いている間ずっと出る」武装のための指定です。**
	/// 1以上にすると持続（active）の意味が変わり、次の形になります。
	///
	/// | | 意味 |
	/// |---|---|
	/// | `active` | **最低保証。** 単発で押しても、このフレーム数ぶんは撃ちます |
	/// | `holdFrames` | **上限。** 押し続けてもここで打ち切って硬直へ移ります |
	/// | `burstInterval` | 発射間隔。この設定では最初から最後まで一定です |
	///
	/// ボタンを離したフレームで持続が終わります（`active` まで届いていればその場で、
	/// まだなら `active` を満たしてから）。**`burstCount` は見ません。**
	/// 発数は撃った長さと `burstInterval` で決まるためです。
	///
	/// 60fps基準なので、0.8秒撃ち続けたいなら 48 です（秒で書かないこと）。
	/// </remarks>
	int holdFrames = 0;

	/// <summary>
	/// この技だけ別のボーンから撃つときの名前。空なら技表の `muzzleJoint`。
	/// </summary>
	/// <remarks>
	/// 頭部バルカンのように、手に持った銃とは別の場所から出る武装のためのものです。
	/// **`muzzleOffset` はここで指定したボーンの空間で解釈されます。**
	/// 名前を書いてもモデルにそのボーンが無ければ、機体ローカルのオフセットに落ちます。
	/// </remarks>
	std::string muzzleJoint;

	/// <summary>
	/// 左右の砲門から交互に撃つか。
	/// </summary>
	/// <remarks>
	/// true にすると、`muzzleOffset` の **x を反転した位置と交互に**出ます。
	/// 頭の左右に砲門がある武装（バルカン）はこれで両方から出ているように見えます。
	///
	/// 同時に2発出すのではなく交互です。発数と威力の計算が
	/// `burstInterval` だけで決まる形を崩さないためで、見た目も実物に近くなります。
	/// </remarks>
	bool mirrorMuzzle = false;

	/// <summary>
	/// 狙い先ではなく、上半身が向いている方向へ撃つか。
	/// </summary>
	/// <remarks>
	/// **バルカンのように「向いているほうへ撒く」武装のための指定です。**
	/// 既定の false では、対象がいればその中心へ正確に向けて撃ちます。
	///
	/// true にすると `Context::upperBodyForward`（背骨が実際に向いた方向）を使うので、
	/// 背骨の限界（±80度）を超えた相手には**当たりません**。それが狙いです。
	/// 振り向き撃ちを持たせない（`faceTarget: false`）武装と組み合わせてください。
	///
	/// 誘導は別物です。曲げたくないなら `homing` を 0 にしてください。
	/// </remarks>
	bool aimAlongUpperBody = false;

	/// <summary>見た目（ビーム）。length が0以下なら従来の球で描きます</summary>
	BeamSpec beam;
};

/// <summary>
/// 格闘の当たり判定。
/// </summary>
/// <remarks>
/// 弾を出さずに ActionSystem が直接判定します。持続フレームの間だけ機体の前に
/// 球を置き、1段につき1回だけ当たります。
///
/// 弾（BulletManager）を流用しないのは、弾が自分で動いてしまうからです。
/// 刀身の位置に判定を置きたいので、機体に貼り付いた球のほうが素直に合います。
/// </remarks>
struct MeleeSpec {
	/// <summary>この技が近接判定を持つか。false なら代わりに弾を撃ちます</summary>
	bool enabled = false;
	/// <summary>判定の半径</summary>
	float radius = 3.5f;
	/// <summary>機体ローカルでの判定の中心。x:右 y:上 z:前</summary>
	MyMath::Vector3 offset = { 0.0f, 4.0f, 4.5f };
};

/// <summary>
/// 格闘の突進（誘導移動）。
/// </summary>
/// <remarks>
/// ActionSystem がここから1フレーム分の速度を作り、Locomotion へ
/// 「外部速度」として渡します。Locomotion 側は誰が何のために指示したのかを
/// 知らないままなので、移動層と技層の分離は保たれます。
///
/// 速度は他の移動と同じく「1フレームあたりの距離」です（秒速で書かない）。
///
/// 距離は水平ではなく**3次元で測ります**。目指す点も機体の足元ではなく
/// MeleeSpec::offset の位置（刃の位置）なので、浮いている相手には上がり、
/// 地上の相手には降りていきます。ここを水平に潰すと、空中で振ったときに
/// 相手の頭上を素通りして必ず空振りします。
/// </remarks>
struct AdvanceSpec {
	/// <summary>1フレームあたりの前進距離。0なら突進しない</summary>
	float speed = 0.0f;
	/// <summary>
	/// 突進を続ける上限フレーム数。ここに達したら、届いていなくても斬りかかります。
	/// </summary>
	/// <remarks>
	/// 相手に届いた時点（stopDistance）で突進は打ち切られるので、
	/// 実際の突進の長さは相手との距離で変わります。ここで決まるのは
	/// 「空振りするときにどこまで伸びるか」の上限だけです。
	/// speed × frames が maxRange に届かないと、追える距離の相手にも届きません。
	/// </remarks>
	int frames = 0;
	/// <summary>刃からこの距離より遠い相手は追いかけない（正面へ空振りする）</summary>
	float maxRange = 55.0f;
	/// <summary>
	/// 刃と対象の中心がこの距離まで近づいたら踏み込みを止めます。
	/// </summary>
	/// <remarks>
	/// MeleeSpec::radius と相手の当たり判定半径の合計より小さくしてください。
	/// 大きいと、突進が止まった位置に判定が届かず永久に当たりません。
	/// 0にすると相手に重なります。
	/// </remarks>
	float stopDistance = 3.0f;

	/// <summary>
	/// 突進中に流すアニメーションクリップ名。空ならその技のクリップをそのまま流します。
	/// </summary>
	/// <remarks>
	/// Once 再生です。突進が上限まで伸びてもクリップは末尾で止まり、その姿勢を保持します。
	/// 突進の長さは距離で変わるので、クリップの尺と突進の長さは一致しません。
	/// 「突っ込む姿勢に入るまで」を描いて、末尾を突進中の定常姿勢にしておいてください。
	/// </remarks>
	std::string clip;
};

/// <summary>
/// 技1つ分のフレームデータ。
/// </summary>
/// <remarks>
/// ここに書かれた数値が挙動の唯一の真実です。アニメーションのタイムラインに
/// 発生や硬直を紐づけると、モーションを差し替えるたびにゲームが壊れます。
/// 時間はすべて60fps基準の整数フレームで、秒は一切使いません。
/// </remarks>
struct ActionData {
	std::string name;
	ActionInput input = ActionInput::Shot;

	/// <summary>
	/// 入力から直接は出せない技か。格闘の2段目以降がこれです。
	/// </summary>
	/// <remarks>
	/// 同じ input を持つ技が複数あっても、ボタンで出るのは derivedOnly でない
	/// 最初の1つだけになります（ActionTable::IndexOf がここを見ます）。
	/// </remarks>
	bool derivedOnly = false;

	/// <summary>
	/// 技を出した瞬間に鳴らす音の id。空なら鳴りません。
	/// </summary>
	/// <remarks>
	/// **格闘の振りの音がこれです。** 弾の出る技は、発射の瞬間に `bullet.sound` が鳴るので
	/// ふつうは空のままにします（両方書くと、押した瞬間と撃った瞬間の2回鳴ります）。
	///
	/// 機体ごとに違うので、コードではなくここ（技表）に置きます。
	/// </remarks>
	std::string sound;

	/// <summary>
	/// HUDの武装欄に出すアイコンの絵。空なら出しません。
	/// </summary>
	/// <remarks>
	/// **弾数を持つ技（＝HUDに行が出る技）にだけ意味があります。**
	/// 機体ごとに違うものなので、コードではなくここ（技表）に置いています。
	///
	/// 大きさは枠（`HudLayout::weaponIcon`）が決めますが、**縦横比は絵から取ります**。
	/// 描き直して縦横が変わっても潰れません。
	/// </remarks>
	std::string icon;

	/// <summary>
	/// この技を出している間に持たせる武器のサブメッシュ名。空なら持ち替えない。
	/// </summary>
	/// <remarks>
	/// 名前は Blender のオブジェクト名です（`Rifle` / `Saber`）。
	/// モデルにそのサブメッシュが無ければ何も起きません。
	/// </remarks>
	std::string weapon;

	// --- フレーム ---
	/// <summary>発生。入力から弾が出るまで</summary>
	int startup = 12;
	/// <summary>持続。弾が出ているフレーム数</summary>
	int active = 1;
	/// <summary>硬直。持続の後、行動できない時間</summary>
	int recovery = 30;

	/// <summary>技中に移動入力を受け付けるか</summary>
	bool canMove = false;

	/// <summary>
	/// 上半身だけで出す技か。
	/// </summary>
	/// <remarks>
	/// true にすると、下半身は移動状態のクリップ（走り・BD・落下）のまま、
	/// 胸から上だけがこの技のクリップになります。EXVSの「走りながら撃つ」がこれです。
	///
	/// 見た目だけの指定で、発生も硬直も判定も変わりません。
	/// 「動きながら出せるか」は canMove の担当なので、混ぜないでください
	/// （撃ちながら動けない技を上半身だけで見せる、という組み合わせもあり得ます）。
	/// 格闘のように下半身が主役の技では false のままにしてください。
	/// </remarks>
	bool upperBody = false;

	/// <summary>
	/// 狙い先へ**腕**を向けるか（右肩の追加回転）。
	/// </summary>
	/// <remarks>
	/// 既定は true で、手に持った銃を構える技はこれで正解です。背骨が捻り切れない角度を
	/// 腕が補って、相手を指し続けます。
	///
	/// **頭部バルカンのように手を使わない武装は false にしてください。**
	/// true のままだと、下ろしている腕が最大100度ねじれて、
	/// 横を向いて撃ったときに肩から下が明後日の方向へ曲がります。
	///
	/// `upperBody` とは別物です。あちらは「胸から上を技のクリップにするか」で、
	/// こちらは「腕を狙い先へ向けるか」。同じフラグに畳まないでください
	/// （頭で撃つ技は、上半身のモーションは要るが腕は動かしたくない）。
	/// </remarks>
	bool aimWithArm = true;

	/// <summary>
	/// 撃つときにロック対象を向くか（振り向き撃ち）。
	/// </summary>
	/// <remarks>
	/// 技を出した瞬間に相手へ背を向けていたら、機体をロック方向へ向け直し、
	/// 技のあいだ水平の勢いを殺します。EXVSの振り向き撃ちがこれです。
	/// 相手のほうを向いて撃った場合は何も起きないので、canMove の技は
	/// 移動を保ったまま撃てます（BD撃ちが成立するのはこの差です）。
	/// </remarks>
	bool faceTarget = false;

	// --- 弾数 ---
	/// <summary>最大弾数。0以下なら弾数無限（格闘はこちら）</summary>
	int ammoMax = 8;
	/// <summary>1発戻るまで（Constant）／全弾戻るまで（Magazine）のフレーム数</summary>
	int reloadFrames = 180;
	ReloadType reloadType = ReloadType::Constant;

	/// <summary>
	/// 1発ごとに弾数を消費するか（JSONでは `ammo.perBullet`）。
	/// </summary>
	/// <remarks>
	/// 既定は false で、**弾数は技1回につき1消費**です（「3点バーストを8回撃てる」）。
	/// マシンガンでこれをやると「8回ぶん撃ち続けられる」になって数字の意味が消えるので、
	/// 持続射撃（`BulletSpec::holdFrames`）の武装ではこちらを true にして、
	/// 弾倉の残弾そのものとして扱います。
	///
	/// true のとき、**撃っている途中で弾が尽きたらその場で持続が終わります**。
	/// 押し続けても再開しません（リロードで1発戻るたびに再開すると、
	/// 息継ぎしながら無限に撃ち続けて見えます）。
	/// </remarks>
	bool ammoPerBullet = false;

	// --- キャンセル ---
	/// <summary>技開始から数えて、このフレーム以降キャンセル可能になる</summary>
	int cancelFrom = 14;
	/// <summary>キャンセルして出せる移動行動。空ならキャンセル不可</summary>
	std::vector<CancelTarget> cancelInto;

	/// <summary>
	/// キャンセルして出せる技の名前。射撃→格闘などはこちらに書きます。
	/// </summary>
	/// <remarks>
	/// 受け付けるボタンは、書いた技自身の input から決まります。
	/// cancelFrom は cancelInto と共通です。
	/// </remarks>
	std::vector<std::string> cancelActions;

	// --- 派生（格闘の多段） ---

	/// <summary>
	/// 派生先の技名。空なら派生しない。
	/// </summary>
	/// <remarks>
	/// 派生とキャンセルは別物です。キャンセルが「今の技を捨てて別の技を出す」のに対し、
	/// 派生は同じ連撃の続きなので、受付フレームを技ごとに持ちます。
	/// </remarks>
	std::string next;

	/// <summary>派生が成立し始めるフレーム（技開始から数える）</summary>
	int deriveFrom = 0;

	/// <summary>
	/// 派生を受け付ける最後のフレーム。これを過ぎたら先行入力も捨てます。
	/// </summary>
	/// <remarks>
	/// 受付より前に押した入力は溜めておいて、窓が開いた瞬間に出します
	/// （先行入力）。押しっぱなしを要求すると連撃がボタン連打ゲームになるためです。
	/// </remarks>
	int deriveUntil = 0;

	BulletSpec bullet;
	MeleeSpec melee;
	AdvanceSpec advance;

	// --- 被弾側に与えるもの ---
	float damage = 75.0f;
	float downValue = 2.0f;

	/// <summary>
	/// 当てたときに強制する反応。
	/// </summary>
	/// <remarks>
	/// よろけ指定でも、相手のダウン値が上限に達していれば強制ダウンに昇格します。
	/// 判断するのは受け側（Status）なので、ここはあくまで技側の希望です。
	/// </remarks>
	bool causesDown = false;

	/// <summary>
	/// 当てたときに相手をのけぞらせるか（JSONでは `causesStagger`）。
	/// </summary>
	/// <remarks>
	/// **マシンガンのように毎フレーム近く当たる武装だけ false にしてください。**
	/// 1発ごとによろけを取ると、当て続けているあいだ相手が永久に動けなくなります
	/// （よろけに入り直すたびに硬直が延び続けるため）。
	///
	/// false でも無力化できないわけではありません。ダウン値は普通に溜まるので、
	/// 上限に達したところで強制ダウンへ昇格します。
	///
	/// `causesDown` が true ならこちらは無視されます（ダウンのほうが強い指定です）。
	/// </remarks>
	bool causesStagger = true;

	/// <summary>
	/// この技が相手に要求する反応。`causesDown` / `causesStagger` を1つに畳んだもの。
	/// </summary>
	/// <remarks>
	/// **弾と格闘の両方がここを通します。** 2箇所で bool から組み立てていると、
	/// 片方だけ新しい指定に追従していない状態が起きます。
	/// </remarks>
	HitReaction GetReaction() const {
		if (causesDown) {
			return HitReaction::Down;
		}
		return causesStagger ? HitReaction::Stagger : HitReaction::None;
	}

	/// <summary>キャンセルしなかった場合の総フレーム数</summary>
	int TotalFrames() const { return startup + active + recovery; }

	/// <summary>指定のキャンセル先が許可されているか</summary>
	bool CanCancelInto(CancelTarget target) const;
};
