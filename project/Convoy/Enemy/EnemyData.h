#pragma once
#include "EwanEngine.h"
#include <string>
#include <unordered_map>
#include <vector>

/// <summary>敵の動き方。どの動き方を使うかは種類ごとのデータ（behavior）で決める</summary>
enum class EnemyBehavior {
	/// <summary>地面を歩く。壁で折り返す（クリボー型）</summary>
	kWalker,
	/// <summary>空から近づいてきて、数発撃って去る</summary>
	kFlyer,
	/// <summary>ボス。歩いて近づき、近接攻撃と狙い撃ちをする。体力が半分を切ると激しくなる</summary>
	kBoss,
};

/// <summary>
/// 敵の見た目のモデル（glTF。resources/<name>/<name>.glb）と、そのアニメーションの使い方。
/// </summary>
/// <remarks>name が空なら、モデルを使わず当たりの大きさの球で描く。</remarks>
struct EnemyModelData {
	/// <summary>モデル名。resources/<name>/<name>.glb を読む（クリップも同じファイル）</summary>
	std::string name;
	/// <summary>モデルの大きさ（当たりの高さに見た目を合わせる）</summary>
	float scale = 1.0f;
	/// <summary>右を向くときの回転（度）。左を向くときは逆。モデルが奥（+Z）を向いて作られていれば 90</summary>
	float yawRightDegrees = 90.0f;
	/// <summary>モデルの原点から足元までの高さ（モデルの単位）。原点が足元なら 0</summary>
	float footOffset = 0.0f;
	/// <summary>状態ごとのクリップ名（"idle" → "Idle" のような対応）。どの状態の名前を使うかは動き方ごとに決まっている</summary>
	std::unordered_map<std::string, std::string> clips;
	/// <summary>弾を出すボーン。空か見つからなければ体の前から</summary>
	std::string muzzleJoint;
	/// <summary>銃口のボーンから、向いている側へ弾の出る位置をずらす量（モデルの単位）</summary>
	float muzzleForward = 0.0f;
	/// <summary>攻撃ごとに出す武器（サブメッシュ名）。近接・射撃のときだけ出し、それ以外は defaultWeapon を出す</summary>
	std::string meleeWeapon;
	std::string shotWeapon;
	std::string defaultWeapon;

	/// <summary>
	/// モデルの前（+Z。Blender の -Y）をどこへ向けるか。空なら左右の向き（yawRightDegrees）で回す。
	/// "player" ならプレイヤーの方へ、"fixed" なら aimDegrees の方へ向ける。
	/// </summary>
	/// <remarks>向けるときは footOffset を使わず、当たりの中心から前へ aimPivot だけ戻した所にモデルの原点を置く。</remarks>
	std::string aim;
	/// <summary>aim が "fixed" のときの向き（度）。0 で右、90 で上、-90 で下</summary>
	float aimDegrees = -90.0f;
	/// <summary>モデルの原点から前へ aimPivot（モデルの単位）の所を、当たりの中心に合わせる</summary>
	float aimPivot = 0.0f;
	/// <summary>向きを変える速さ（度/フレーム）。0 ならすぐ向く</summary>
	float aimTurnDegrees = 0.0f;
	/// <summary>"idle" のクリップの再生速度（出てきたときからずっと流す）</summary>
	float idleSpeed = 1.0f;

	/// <summary>クリップ名。無ければ空</summary>
	const std::string& Clip(const std::string& key) const {
		static const std::string kEmpty;
		const auto it = clips.find(key);
		return (it != clips.end()) ? it->second : kEmpty;
	}
};

/// <summary>
/// 敵1種類分の数値。resources/enemies/enemies.json に種類名をキーにして並べる。
/// </summary>
/// <remarks>
/// 種類（"walker" など）ごとの違いはここに置き、コードに種類名で分岐を書かない。
/// 種類を増やすときは、既存の動き方なら JSON に1つ足すだけで済む。
/// 動き方ごとの項目も1つの構造体に並べてある（使わない項目は無視される）。
/// </remarks>
struct EnemyData {
	EnemyBehavior behavior = EnemyBehavior::kWalker;

	/// <summary>見た目のモデル。name が空なら球で描く</summary>
	EnemyModelData model;

	// --- 共通 ---
	/// <summary>耐久。弾1発で1減る</summary>
	int hp = 1;
	/// <summary>当たりの大きさ（半分）。見た目もこれに合わせる</summary>
	MyMath::Vector2 halfSize = { 0.9f, 0.9f };
	MyMath::Vector4 color = { 0.6f, 0.35f, 0.2f, 1.0f };
	/// <summary>プレイヤーが触れたときのダメージ</summary>
	int contactDamage = 1;
	/// <summary>倒したときにプレイヤーが得る経験値（レベルの上がり方は resources/player/level.json）</summary>
	int exp = 1;

	// --- walker ---
	/// <summary>歩く速さ（1フレームあたり）</summary>
	float walkSpeed = 0.06f;
	/// <summary>足場の端で折り返すか。false ならそのまま落ちる（クリボーと同じ）</summary>
	bool turnAtEdge = false;
	float gravity = 0.02f;
	float maxFallSpeed = 0.6f;

	// --- flyer ---
	/// <summary>近づくときの速さ（1フレームあたり）</summary>
	float flySpeed = 0.25f;
	/// <summary>
	/// プレイヤーの足元からどれだけ上に留まるか。人型の弾は真横にしか飛ばないので、
	/// ジャンプの頂点で弾が届く高さ（今は足元から約 4.8）より体の下端を低くしておかないと倒せない
	/// </summary>
	float hoverHeight = 4.0f;
	/// <summary>プレイヤーから横にどれだけ離れて留まるか（来た側に留まる）</summary>
	float hoverOffsetX = 4.0f;
	/// <summary>留まっている間、プレイヤーの動きについていく速さ（1フレームに残りのどれだけ近づくか）</summary>
	float followRate = 0.04f;
	/// <summary>着いてから1発目を撃つまでのフレーム数（予備動作。避ける猶予）</summary>
	int windupFrames = 30;
	int shotCount = 3;
	/// <summary>弾と弾の間のフレーム数</summary>
	int shotInterval = 25;
	/// <summary>撃ち終わってから去り始めるまでのフレーム数</summary>
	int leaveDelay = 30;
	/// <summary>去るときの速さ（1フレームあたり）</summary>
	float leaveSpeed = 0.25f;
	/// <summary>弾の速さ（1フレームあたり）。撃った瞬間のプレイヤーの位置へまっすぐ飛ぶ</summary>
	float bulletSpeed = 0.22f;
	int bulletDamage = 1;

	// --- boss（walkSpeed・gravity・maxFallSpeed・shotCount・bulletSpeed・bulletDamage も使う） ---
	/// <summary>出てきてから動き出すまでのフレーム数（部屋に入って身構える猶予）</summary>
	int introFrames = 60;
	/// <summary>歩いて近づく長さ。近接の間合いに入らないままこれだけ歩いたら、撃つ</summary>
	int walkFrames = 90;
	/// <summary>ジャンプの初速。上の足場（4マス上）に乗れる高さにする</summary>
	float jumpSpeed = 0.6f;
	/// <summary>プレイヤー（足元）がこれだけ上にいて、横にも近いならジャンプして追う</summary>
	float jumpTriggerHeight = 4.0f;
	float jumpTriggerRange = 8.0f;
	/// <summary>プレイヤーとの横の距離（中心どうし）がこれ以下なら近接攻撃に入る</summary>
	float meleeRange = 5.0f;
	/// <summary>近接攻撃の当たりの、体の前端からの長さ</summary>
	float meleeReach = 3.0f;
	/// <summary>
	/// 近接攻撃の当たりの高さ（ボスの足元から）。人型の頭の位置を振るので、背の低い乗り物ならくぐれる。
	/// 人型の高さは 3.0、乗り物は 1.8
	/// </summary>
	float meleeBottom = 2.0f;
	float meleeTop = 4.5f;
	int meleeWindupFrames = 30;
	int meleeActiveFrames = 8;
	int meleeRecoverFrames = 40;
	int meleeDamage = 1;
	/// <summary>振るときに踏み込む速さ</summary>
	float meleeLungeSpeed = 0.15f;
	int shotWindupFrames = 25;
	int shotRecoverFrames = 30;
	/// <summary>体力が半分を切ってからの弾の数と、弾どうしの角度（度）</summary>
	int angryShotCount = 3;
	float angrySpreadDegrees = 15.0f;
	/// <summary>体力が半分を切ってからの、溜め・隙・歩く長さの倍率（小さいほど速い）</summary>
	float angryTimeScale = 0.7f;

	// --- boss の叩きつけ（跳び上がってプレイヤーの真上から落ち、着地で左右に衝撃波） ---
	/// <summary>撃つのと叩きつけを交互に出す。これだけ撃つ番を挟んだら叩きつける（1 で毎回叩きつけ）</summary>
	int slamEvery = 2;
	/// <summary>プレイヤーが乗り物なら、順番を待たずに叩きつけを選ぶか（衝撃波はジャンプでしか避けられない）</summary>
	bool slamWhenPlayerVehicle = true;
	/// <summary>身をかがめる溜め</summary>
	int slamWindupFrames = 30;
	/// <summary>跳び上がる速さと、跳び上がる高さ（跳んだ場所の足元から）</summary>
	float slamRiseSpeed = 0.8f;
	float slamHeight = 14.0f;
	/// <summary>空中でプレイヤーの真上へ寄っていく長さと速さ。このあいだ地面に落下地点の印が出る</summary>
	int slamTrackFrames = 50;
	float slamTrackSpeed = 0.35f;
	/// <summary>真上で止まってから落ち始めるまで（避ける猶予）</summary>
	int slamHangFrames = 15;
	/// <summary>落ちる速さ。1フレームに1マス（2）より小さくする（床のすり抜け防止）</summary>
	float slamFallSpeed = 1.0f;
	/// <summary>着地のあとの隙（反撃の機会）</summary>
	int slamRecoverFrames = 60;
	/// <summary>
	/// 衝撃波。地面を左右へ這う。高さ（半分×2）を乗り物の背（1.8）より高くして、ジャンプでしか避けられないようにする。
	/// 人型のジャンプは約 3 跳ぶので越えられる
	/// </summary>
	float shockwaveSpeed = 0.3f;
	float shockwaveHalfWidth = 0.6f;
	float shockwaveHalfHeight = 1.1f;
	int shockwaveLifeFrames = 150;
	int shockwaveDamage = 1;

	// --- boss のアニメーションの合わせ方（モデルのクリップのフレーム数。60fps） ---
	/// <summary>近接のクリップで、当たりが出始めるフレームと当たりの長さ、全体の長さ。溜め・当たり・隙にこの区間が収まるよう再生速度を変える</summary>
	int meleeClipStartup = 12;
	int meleeClipActive = 12;
	int meleeClipTotal = 80;
	/// <summary>撃つクリップで、弾が出るフレームと全体の長さ</summary>
	int shotClipFire = 10;
	int shotClipTotal = 59;
	/// <summary>
	/// 叩きつけのクリップ（大剣を振りかぶって地面へ叩きつける技）の合わせ方。
	/// 溜めのあいだに 0〜slamClipHold（振りかぶり）を流し、跳んでから着地までは slamClipHold で止める（頭上に掲げたまま落ちてくる）。
	/// 着地したら残り（叩きつけ〜立ち直り。slamClipTotal まで）を着地後の隙の長さで流しきる
	/// </summary>
	int slamClipHold = 8;
	int slamClipTotal = 120;
	/// <summary>歩くクリップの再生速度（歩く速さに合わせる）</summary>
	float runAnimSpeed = 0.6f;
};

/// <summary>
/// 敵の種類名 → 数値の表。
/// </summary>
/// <remarks>
/// ファイルが無くても、"walker"・"flyer"・"boss" はコードの既定値で動く。
/// JSON のキー名を打ち間違えると黙って既定値が残るので、知らないキーは出力ウィンドウに警告を出す。
/// </remarks>
class EnemyTable {
public:
	void Load(const std::string& path);

	/// <summary>無ければ nullptr</summary>
	const EnemyData* Find(const std::string& type) const;

	/// <summary>表にある種類名（エディタの選択肢に使う）</summary>
	std::vector<std::string> GetTypeNames() const;

private:
	std::unordered_map<std::string, EnemyData> table_;
};
