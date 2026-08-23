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

	/// <summary>ヒットを適用します。</summary>
	virtual void ApplyHit(const HitInfo& hit) = 0;
};
