#pragma once
#include "BulletSpawner.h"
#include "HitInfo.h"
#include "Math/MyMath.h"

/// <summary>
/// 飛んでいる弾1発分の状態。
/// </summary>
/// <remarks>
/// 描画リソースは持ちません。BulletManager が共有の球モデルを
/// この座標に置き直して描くだけです。
/// </remarks>
struct Bullet {
	bool alive = false;

	MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
	/// <summary>正規化済みの進行方向</summary>
	MyMath::Vector3 direction = { 0.0f, 0.0f, 1.0f };

	float speed = 3.5f;
	float radius = 0.8f;
	int lifeFrames = 120;
	int elapsedFrames = 0;

	/// <summary>1フレームあたり進行方向を目標へ寄せる率。0で直進</summary>
	float homing = 0.0f;

	/// <summary>
	/// 誘導先。nullptr なら直進します。
	/// </summary>
	/// <remarks>
	/// 生ポインタなので、撃った相手が破棄されると宙に浮きます。
	/// M2では機体が消えないので成立していますが、撃破やウェーブ制を入れる時点で
	/// 「消えた対象を指している弾を直進に戻す」始末が必要になります。
	/// </remarks>
	const ITargetProvider* target = nullptr;

	float damage = 0.0f;
	float downValue = 0.0f;
	HitReaction reaction = HitReaction::Stagger;

	/// <summary>撃った本人。自分の弾に当たらないようにするためだけに持ちます</summary>
	const IHittable* owner = nullptr;

	/// <summary>
	/// 前フレームの位置。
	/// </summary>
	/// <remarks>
	/// 弾速が半径より大きいと、点で判定した瞬間には既に相手を通り過ぎています。
	/// 前フレームからの線分で判定するために保持しています。
	/// </remarks>
	MyMath::Vector3 previousPosition = { 0.0f, 0.0f, 0.0f };
};
