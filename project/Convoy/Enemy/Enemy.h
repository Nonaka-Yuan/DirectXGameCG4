#pragma once
#include "CameraView.h"
#include "EnemyData.h"
#include "EwanEngine.h"
#include <memory>
#include <vector>

class Player;
class Stage;

/// <summary>敵が撃ちたい弾。敵は並べるだけで、実際に出すのは EnemyManager</summary>
struct EnemyShot {
	MyMath::Vector2 position;
	MyMath::Vector2 velocity;
	int damage;
};

/// <summary>敵の Update に渡すもの</summary>
struct EnemyContext {
	const Stage& stage;
	const Player& player;
	/// <summary>今カメラが映している範囲。画面の外から出てくる・画面の外へ去る判断に使う</summary>
	CameraView view;
	/// <summary>撃つ弾はここに足す</summary>
	std::vector<EnemyShot>& shots;
};

/// <summary>
/// 敵の共通部分。動き方は派生クラス（WalkerEnemy・FlyerEnemy）が Update で決める。
/// </summary>
/// <remarks>
/// 位置はプレイヤーと同じく足元の中心で持ち、当たりは data の halfSize の四角。
/// 倒された・画面から去ったら IsFinished が true になり、EnemyManager が片付ける。
/// </remarks>
class Enemy {
public:
	virtual ~Enemy() = default;

	/// <summary>data は EnemyTable の中を指す（表は敵より長生きする）</summary>
	void Initialize(const EnemyData& data, const MyMath::Vector2& position);

	/// <summary>出てきた瞬間に1回。最初の向きや、出てくる位置を決める</summary>
	virtual void OnSpawn(const EnemyContext& context) { (void)context; }

	virtual void Update(EnemyContext& context) = 0;

	/// <summary>当たったときの点滅と、続けて当たらないための待ちを進め、見た目を位置に合わせる</summary>
	void UpdateCommon();

	void Draw(EwanEngine::Model& model, const EwanEngine::Camera& camera);

	/// <summary>ダメージを受ける。耐久が尽きたら倒れる</summary>
	void TakeDamage(int damage);

	/// <summary>今ダメージを受けられるか（当たった直後は少しのあいだ受けない。突進が何フレームも重なって一度に削り切らないように）</summary>
	bool CanBeHit() const { return !isFinished_ && hitCooldown_ == 0; }

	bool IsFinished() const { return isFinished_; }

	MyMath::Vector2 GetCenter() const { return { position_.x, position_.y + data_->halfSize.y }; }
	const MyMath::Vector2& GetHalfSize() const { return data_->halfSize; }
	const MyMath::Vector2& GetPosition() const { return position_; }
	int GetContactDamage() const { return data_->contactDamage; }

protected:
	void Finish() { isFinished_ = true; }

	const EnemyData* data_ = nullptr;
	/// <summary>足元の中心</summary>
	MyMath::Vector2 position_ = { 0.0f, 0.0f };
	MyMath::Vector2 velocity_ = { 0.0f, 0.0f };

private:
	EwanEngine::WorldTransform transform_;
	EwanEngine::ObjectColor color_;
	int hp_ = 1;
	/// <summary>ダメージを受けてから次に受けられるまでの残りフレーム</summary>
	int hitCooldown_ = 0;
	/// <summary>当たったときに白く光らせる残りフレーム</summary>
	int flashTimer_ = 0;
	bool isFinished_ = false;
};

/// <summary>data の behavior に合う敵を作る</summary>
std::unique_ptr<Enemy> CreateEnemy(const EnemyData& data, const MyMath::Vector2& position);
