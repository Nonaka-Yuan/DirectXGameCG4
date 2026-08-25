#pragma once
#include "BulletSpawner.h" // ITargetProvider
#include "Math/MyMath.h"

/// <summary>
/// 被弾したときに相手に強制する反応。
/// </summary>
/// <remarks>
/// どれになるかは技のデータで決まりますが、実際にその通りになるとは限りません。
/// ダウン値が上限に達していれば、よろけ指定の技でも強制ダウンに昇格します。
/// </remarks>
enum class HitReaction {
	/// <summary>よろけ。short な硬直だけで、地上なら立ったまま</summary>
	Stagger,
	/// <summary>ダウン。強制的に浮かせて転ばせる</summary>
	Down,
};

/// <summary>
/// 1ヒット分の情報。
/// </summary>
struct HitInfo {
	/// <summary>補正前のダメージ</summary>
	float damage = 0.0f;

	/// <summary>このヒットで加算されるダウン値</summary>
	float downValue = 0.0f;

	/// <summary>技が指定する反応</summary>
	HitReaction reaction = HitReaction::Stagger;

	/// <summary>被弾方向（弾の進行方向）。のけぞりとダウンの吹き飛びに使う</summary>
	MyMath::Vector3 direction = { 0.0f, 0.0f, 1.0f };

	/// <summary>
	/// 当たった位置（ワールド）。火花を散らす場所です。
	/// </summary>
	/// <remarks>
	/// **弾と格闘の両方がここを埋めます。** 被弾エフェクトを当たった側
	/// （`Character::ApplyHit`）で1箇所にまとめられるので、
	/// 攻撃の出どころごとにエフェクトを書かずに済みます。
	///
	/// 挙動には使いません。埋め忘れても当たり判定もダメージも変わらないので、
	/// **見た目が原点に出たらここの埋め忘れ**を疑ってください。
	/// </remarks>
	MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
};

/// <summary>
/// 陣営。誰が誰を殴れるかは、これだけで決まります。
/// </summary>
/// <remarks>
/// **対象の一覧を陣営ごとに分けて持たないでください。**
/// 以前は「敵が殴れる相手」の vector を別に作って自機だけ入れていましたが、
/// 弾のほうは持ち主しか見ていなかったので、敵の弾は敵に当たったままでした。
/// 一覧で分ける方式は、攻撃の種類が増えるたびに同じ穴が開きます。
///
/// 対戦は1v多数なので2つで足ります。中立や同士討ちが要るなら、ここへ足したうえで
/// `IsHostile` を直せば、弾も格闘も同時に追従します。
/// </remarks>
enum class Team {
	/// <summary>自機側</summary>
	Player,
	/// <summary>敵側</summary>
	Enemy,
};

/// <summary>
/// 弾が当たる対象の窓口。
/// </summary>
/// <remarks>
/// ITargetProvider（誘導先）を兼ねます。弾と当たり判定は Character を知らないまま
/// 動くので、判定のロジックをゲーム起動なしで回せます。
/// </remarks>
class IHittable : public ITargetProvider {
public:
	/// <summary>当たり判定の半径</summary>
	virtual float GetHitRadius() const = 0;

	/// <summary>今このフレームに当たってよいか（無敵中・撃破済みなら false）。</summary>
	virtual bool IsHittable() const = 0;

	/// <summary>
	/// どちらの陣営か。
	/// </summary>
	/// <remarks>
	/// **既定値をあえて持たせていません。** 実装するときに必ず考えることになるので、
	/// 「設定し忘れて敵の弾が敵に当たる」が起きません。
	/// </remarks>
	virtual Team GetTeam() const = 0;

	/// <summary>ヒットを適用します。</summary>
	virtual void ApplyHit(const HitInfo& hit) = 0;
};

/// <summary>
/// 攻撃側から見て、その相手を攻撃してよいか。
/// </summary>
/// <remarks>
/// **弾も格闘もここを通してください。** 判定を書き分けると、片方だけ陣営を見る状態に戻ります。
///
/// 持ち主が不明（`attacker == nullptr`）な攻撃は誰にでも当たります。
/// 持ち主を辿れない以上、味方判定のしようがないためです。
/// </remarks>
inline bool IsHostile(const IHittable* attacker, const IHittable* target) {
	if (!target) {
		return false;
	}
	if (!attacker) {
		return true; // 持ち主不明の攻撃は素通しする
	}
	if (attacker == target) {
		return false; // 自分の攻撃は自分に当たらない
	}
	return attacker->GetTeam() != target->GetTeam();
}
