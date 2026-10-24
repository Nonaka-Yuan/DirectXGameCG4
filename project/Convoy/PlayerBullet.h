#pragma once
#include "EwanEngine.h"
#include <array>

/// <summary>
/// 弾の見た目の設定（全弾で共有）。持ち主（Player）が作り、Draw のたびに渡す。
/// </summary>
/// <remarks>
/// エネルギー弾に見せるための重ね方:
/// 芯（ライティング無しの明るい球）→ 内側の光 → 外側のにじみ（どちらも加算合成）、後ろに残像（加算合成）。
/// 加算合成の球は内側から外側の順に描く（外側ほど手前に面があるので、先に描くと内側が隠れる）。
/// </remarks>
struct PlayerBulletLook {
	/// <summary>芯（ライティング無し）と、光（加算合成・ライティング無し）の球</summary>
	EwanEngine::Model* coreModel = nullptr;
	EwanEngine::Model* glowModel = nullptr;
	EwanEngine::ObjectColor* coreColor = nullptr;
	EwanEngine::ObjectColor* glowColor = nullptr;
	EwanEngine::ObjectColor* haloColor = nullptr;
	/// <summary>残像の色。kTrailCount 個並んでいる（後ろほど薄い）</summary>
	EwanEngine::ObjectColor* trailColors = nullptr;

	/// <summary>弾の半径に対する、芯・内側の光・外側のにじみの大きさ</summary>
	float coreScale = 0.5f;
	float glowScale = 0.85f;
	float haloScale = 1.4f;
	/// <summary>光の脈打ち（大きさの揺れの割合と、速さ（ラジアン/フレーム））</summary>
	float pulseAmount = 0.1f;
	float pulseSpeed = 0.5f;
	/// <summary>残像の大きさ（先頭の残像が弾の半径に対していくつか。後ろほど小さくなる）</summary>
	float trailScale = 0.7f;
	/// <summary>撃った瞬間にふくらむ長さ（フレーム）</summary>
	int popFrames = 4;
};

/// <summary>
/// プレイヤー（人型）が撃つ弾1発。まっすぐ横に飛び、寿命が尽きたら消える。
/// 使い回す前提で、消えている間は「撃てる枠」として残しておく。
/// </summary>
class PlayerBullet {
public:
	/// <summary>残像の数と、残像どうしの間隔（何フレーム前の位置か）</summary>
	static constexpr int kTrailCount = 4;
	static constexpr int kTrailSpacing = 1;

	void Initialize();

	/// <summary>弾を出す。position から velocityX で横に飛び、lifeFrames フレームで消える。radius は当たりの半径</summary>
	void Fire(const MyMath::Vector3& position, float velocityX, int lifeFrames, float radius);

	/// <summary>動かして、見た目（芯・光・残像）を位置に合わせる</summary>
	void Update(const PlayerBulletLook& look);

	void Draw(const PlayerBulletLook& look, const EwanEngine::Camera& camera);

	/// <summary>飛んでいる最中か。false なら撃てる枠</summary>
	bool IsActive() const { return lifeTimer_ > 0; }

	/// <summary>当たったときなどに、寿命を待たずに消す</summary>
	void Deactivate() { lifeTimer_ = 0; }

	const MyMath::Vector3& GetPosition() const { return position_; }

	/// <summary>当たり判定の半径</summary>
	float GetRadius() const { return radius_; }

private:
	/// <summary>何フレーム前までの位置を覚えておくか（残像に使う）</summary>
	static constexpr int kHistory = kTrailCount * kTrailSpacing + 1;

	static void Place(EwanEngine::WorldTransform& transform, const MyMath::Vector3& position, float radius);

	MyMath::Vector3 position_ = { 0.0f, 0.0f, 0.0f };
	float radius_ = 0.5f;
	/// <summary>1フレームあたりの横の速さ（向きの符号つき）</summary>
	float velocityX_ = 0.0f;
	/// <summary>残りフレーム数。0 のとき未使用（撃てる枠）</summary>
	int lifeTimer_ = 0;
	/// <summary>撃ってからのフレーム数（脈打ち・ふくらみに使う）</summary>
	int age_ = 0;

	/// <summary>これまでの位置。history_[0] が1フレーム前</summary>
	std::array<MyMath::Vector3, kHistory> history_{};

	EwanEngine::WorldTransform coreTransform_;
	EwanEngine::WorldTransform glowTransform_;
	EwanEngine::WorldTransform haloTransform_;
	std::array<EwanEngine::WorldTransform, kTrailCount> trailTransforms_;
};
