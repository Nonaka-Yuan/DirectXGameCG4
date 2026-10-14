#pragma once
#include "EwanEngine.h"

/// <summary>
/// プレイヤー（人型）が撃つ弾1発。まっすぐ横に飛び、寿命が尽きたら消える。
/// 使い回す前提で、消えている間は「撃てる枠」として残しておく。
/// </summary>
class PlayerBullet {
public:
	void Initialize();

	/// <summary>弾を出す。position から velocityX で横に飛び、lifeFrames フレームで消える</summary>
	void Fire(const MyMath::Vector3& position, float velocityX, int lifeFrames, float scale);

	void Update();

	/// <summary>モデルは全弾で共有するので、持ち主から受け取る</summary>
	void Draw(EwanEngine::Model& model, const EwanEngine::Camera& camera);

	/// <summary>飛んでいる最中か。false なら撃てる枠</summary>
	bool IsActive() const { return lifeTimer_ > 0; }

	/// <summary>当たったときなどに、寿命を待たずに消す</summary>
	void Deactivate() { lifeTimer_ = 0; }

	const MyMath::Vector3& GetPosition() const { return transform_.translation_; }

	/// <summary>当たり判定の半径。見た目の球と同じ（球の半径を1として、スケールがそのまま半径）</summary>
	float GetRadius() const { return transform_.scale_.x; }

private:
	EwanEngine::WorldTransform transform_;
	/// <summary>1フレームあたりの横の速さ（向きの符号つき）</summary>
	float velocityX_ = 0.0f;
	/// <summary>残りフレーム数。0 のとき未使用（撃てる枠）</summary>
	int lifeTimer_ = 0;
};
