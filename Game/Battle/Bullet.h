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

	/// <summary>
	/// 撃った位置。
	/// </summary>
	/// <remarks>
	/// **長いビームを銃口から伸ばすために使います。** 撃った瞬間から全長で描くと、
	/// 尾が機体を突き抜けて後ろへ飛び出します。進んだ距離で長さを頭打ちにすると、
	/// 銃口から出てくるように見えます。当たり判定には使いません。
	/// </remarks>
	MyMath::Vector3 spawnPosition = { 0.0f, 0.0f, 0.0f };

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

	/// <summary>見た目（ビーム）。技データからそのまま持ってきます</summary>
	BeamSpec beam;

	/// <summary>
	/// ビームのテクスチャ。発射時に1度だけ解決します。
	/// </summary>
	/// <remarks>
	/// パスのままだと毎フレーム文字列で引き直すことになるので、番号にして持ちます。
	/// リソースそのものは持ちません（BulletManager が共有のシリンダーを描くだけ）。
	/// </remarks>
	uint32_t beamTextureHandle = 0;

	/// <summary>ハローのテクスチャ。芯と同じにするなら同じ番号が入ります</summary>
	uint32_t haloTextureHandle = 0;

	/// <summary>
	/// 前フレームの位置。
	/// </summary>
	/// <remarks>
	/// 弾速が半径より大きいと、点で判定した瞬間には既に相手を通り過ぎています。
	/// 前フレームからの線分で判定するために保持しています。
	/// </remarks>
	MyMath::Vector3 previousPosition = { 0.0f, 0.0f, 0.0f };
};
