#pragma once
#include "HitReaction.h"
#include "Game/Action/ActionData.h"
#include "Math/MyMath.h"

/// <summary>
/// 弾の誘導先。位置を問い合わせるためだけの窓口です。
/// </summary>
/// <remarks>
/// ここを Character* にすると、弾とアクション層がモデルや描画まで芋づるで
/// 引きずり込まれます。必要なのは「今どこにいるか」だけなので、そこだけ切り出します。
/// </remarks>
class ITargetProvider {
public:
	virtual ~ITargetProvider() = default;

	/// <summary>狙う点（機体の中心あたり）のワールド座標。</summary>
	virtual MyMath::Vector3 GetCenterPosition() const = 0;
};

/// <summary>
/// 弾の発射先。
/// </summary>
/// <remarks>
/// ActionSystem はこのインターフェースしか知りません。おかげでアクション層は
/// Locomotion と同じく描画に依存せず、フレームデータの検証をゲームを起動せずに回せます。
/// </remarks>
class IHittable;

/// <summary>弾を撃つときに渡す、1発ぶんの発射条件。</summary>
struct FireRequest {
	MyMath::Vector3 position{};
	MyMath::Vector3 direction{};
	BulletSpec spec{};

	/// <summary>誘導先。nullptr なら直進</summary>
	const ITargetProvider* target = nullptr;

	/// <summary>撃った本人。自分の弾に当たらないようにするために使います</summary>
	const IHittable* owner = nullptr;

	float damage = 0.0f;
	float downValue = 0.0f;
	/// <summary>当てたときに強制する反応。ダウン値が上限に達していれば受け側が昇格させます</summary>
	HitReaction reaction = HitReaction::Stagger;
};

class IBulletSpawner {
public:
	virtual ~IBulletSpawner() = default;

	/// <summary>弾を1発撃ちます。空きが無かった場合は false。</summary>
	virtual bool Fire(const FireRequest& request) = 0;

	/// <summary>
	/// この相手を狙って飛んでいる弾の誘導を切ります（ステップの誘導切り）。
	/// </summary>
	/// <remarks>
	/// **弾を消しません。** 誘導が切れて直進になるだけなので、
	/// 進路上に居続ければ当たります。避けたことにはなりません。
	///
	/// 弾に「相手が今ステップしているか」を毎フレーム聞かせる形にはしていません。
	/// そうすると `ITargetProvider`（座標を聞くだけの窓口）に機体の内部事情が漏れます。
	/// 避ける側から押し込むほうが、弾は相手の状態を知らないままで済みます。
	///
	/// 既定は空実装です。撃つだけの差し替え（検証用のダミー）が実装しなくてよいようにしてあります。
	/// </remarks>
	virtual void BreakHoming(const ITargetProvider* dodger) { (void)dodger; }
};
