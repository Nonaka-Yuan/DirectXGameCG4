#pragma once
#include "EnergyOrb.h"
#include "EwanEngine.h"

/// <summary>
/// プレイヤー（人型）が撃つ弾1発。まっすぐ横に飛び、寿命が尽きたら消える。
/// 使い回す前提で、消えている間は「撃てる枠」として残しておく。見た目はエネルギー弾（EnergyOrb）。
/// </summary>
class PlayerBullet {
public:
	void Initialize();

	/// <summary>弾を出す。position から velocityX で横に飛び、lifeFrames フレームで消える。radius は当たりの半径</summary>
	void Fire(const MyMath::Vector3& position, float velocityX, int lifeFrames, float radius);

	/// <summary>動かして、見た目を位置に合わせる</summary>
	void Update(const EnergyOrbLook& look);

	void Draw(const EnergyOrbLook& look, const EwanEngine::Camera& camera);

	/// <summary>飛んでいる最中か。false なら撃てる枠</summary>
	bool IsActive() const { return lifeTimer_ > 0; }

	/// <summary>当たったときなどに、寿命を待たずに消す</summary>
	void Deactivate() { lifeTimer_ = 0; }

	const MyMath::Vector3& GetPosition() const { return position_; }

	/// <summary>当たり判定の半径</summary>
	float GetRadius() const { return radius_; }

private:
	MyMath::Vector3 position_ = { 0.0f, 0.0f, 0.0f };
	float radius_ = 0.5f;
	/// <summary>1フレームあたりの横の速さ（向きの符号つき）</summary>
	float velocityX_ = 0.0f;
	/// <summary>残りフレーム数。0 のとき未使用（撃てる枠）</summary>
	int lifeTimer_ = 0;

	EnergyOrb orb_;
};
