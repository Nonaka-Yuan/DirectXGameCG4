#pragma once
#include "Enemy.h"

/// <summary>
/// 地面を歩く敵（クリボー型）。出てきたときにプレイヤーのいる側へ歩き出し、壁に当たると折り返す。
/// 触れるとダメージ。踏んでも倒せない（弾か突進で倒す）。
/// </summary>
/// <remarks>data.turnAtEdge が true なら足場の端でも折り返す（false なら落ちる）</remarks>
class WalkerEnemy : public Enemy {
public:
	void OnSpawn(const EnemyContext& context) override;
	void Update(EnemyContext& context) override;

private:
	/// <summary>-1（左）か +1（右）</summary>
	float direction_ = -1.0f;
};
