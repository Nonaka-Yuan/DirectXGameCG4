#pragma once
#include "Enemy.h"

/// <summary>
/// 空から来る敵（コンボイの謎の飛行敵）。
/// 画面の上から現れてプレイヤーの斜め上まで飛んできて、狙い撃ちを数発撃ったら空へ去っていく。
/// ブロックは無視して飛ぶ。触れるとダメージ。
/// </summary>
class FlyerEnemy : public Enemy {
public:
	void OnSpawn(const EnemyContext& context) override;
	void Update(EnemyContext& context) override;

private:
	enum class State {
		/// <summary>留まる位置へ飛んでくる</summary>
		kEnter,
		/// <summary>留まって撃つ</summary>
		kAttack,
		/// <summary>空へ去る</summary>
		kLeave,
	};

	/// <summary>留まりたい位置（プレイヤーの斜め上、来た側）</summary>
	MyMath::Vector2 HoverTarget(const EnemyContext& context) const;

	State state_ = State::kEnter;
	/// <summary>来た側。-1（プレイヤーの左）か +1（右）。この側に留まり、この側へ去る</summary>
	float side_ = 1.0f;
	/// <summary>今の状態に入ってからのフレーム数</summary>
	int timer_ = 0;
	int shotsFired_ = 0;
};
