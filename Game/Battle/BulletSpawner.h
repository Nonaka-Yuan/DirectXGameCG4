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
	bool causesDown = false; ///< true でダウン、false でよろけ
};

class IBulletSpawner {
public:
	virtual ~IBulletSpawner() = default;

	/// <summary>弾を1発撃ちます。空きが無かった場合は false。</summary>
	virtual bool Fire(const FireRequest& request) = 0;
};
