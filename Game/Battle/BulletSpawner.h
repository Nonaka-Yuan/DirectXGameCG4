#pragma once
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
class IBulletSpawner {
public:
	virtual ~IBulletSpawner() = default;

	/// <summary>
	/// 弾を1発撃ちます。
	/// </summary>
	/// <param name="target">誘導先。nullptr なら直進</param>
	/// <returns>空きが無かった場合は false</returns>
	virtual bool Fire(const MyMath::Vector3& position, const MyMath::Vector3& direction,
		const BulletSpec& spec, const ITargetProvider* target,
		float damage, float downValue) = 0;
};
