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

/// <summary>敵の体とは別の攻撃の当たり。四角（中心・半分の大きさ）</summary>
struct EnemyAttackBox {
	MyMath::Vector2 center;
	MyMath::Vector2 halfSize;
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
	/// <summary>モデルの更新に渡すカメラ</summary>
	const EwanEngine::Camera& camera;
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

	/// <summary>当たったときの点滅と、続けて当たらないための待ちを進め、見た目（球かモデル）を位置に合わせる</summary>
	void UpdateCommon(const EnemyContext& context);

	/// <summary>体を描く。data にモデルがあればそのモデル、無ければ sphere（当たりの大きさの球）</summary>
	void Draw(EwanEngine::Model& sphere, const EwanEngine::Camera& camera);

	/// <summary>体のほかに描くもの（ボスの近接攻撃の振りなど）。model は球</summary>
	virtual void DrawExtra(EwanEngine::Model& model, const EwanEngine::Camera& camera) { (void)model; (void)camera; }
	/// <summary>加算合成の演出（ボスの衝撃波など）。不透明なものを全部描いたあとに呼ばれる（Model::PreDraw 済み）</summary>
	virtual void DrawEffects(const EwanEngine::Camera& camera) { (void)camera; }

	/// <summary>体とは別の攻撃の当たり（近接攻撃・衝撃波など）。今出ているものを out に足す</summary>
	virtual void CollectAttackBoxes(std::vector<EnemyAttackBox>& out) const { (void)out; }

	/// <summary>ダメージを受ける。耐久が尽きたら倒れる</summary>
	void TakeDamage(int damage);

	/// <summary>今ダメージを受けられるか（当たった直後は少しのあいだ受けない。突進が何フレームも重なって一度に削り切らないように）</summary>
	bool CanBeHit() const { return !isFinished_ && hitCooldown_ == 0; }

	bool IsFinished() const { return isFinished_; }
	/// <summary>倒されたか（画面から去った・落ちたときは false）</summary>
	bool WasDefeated() const { return wasDefeated_; }
	bool IsBoss() const { return data_->behavior == EnemyBehavior::kBoss; }
	/// <summary>残りの体力の割合（0〜1）。ゲージに使う</summary>
	float GetHpRate() const { return data_->hp > 0 ? static_cast<float>(hp_) / static_cast<float>(data_->hp) : 0.0f; }

	MyMath::Vector2 GetCenter() const { return { position_.x, position_.y + data_->halfSize.y }; }
	const MyMath::Vector2& GetHalfSize() const { return data_->halfSize; }
	const MyMath::Vector2& GetPosition() const { return position_; }
	int GetContactDamage() const { return data_->contactDamage; }
	/// <summary>倒したときにプレイヤーが得る経験値</summary>
	int GetExp() const { return data_->exp; }

protected:
	void Finish() { isFinished_ = true; }

	int GetHp() const { return hp_; }

	/// <summary>体の色を変える（予兆で光らせるなど）。当たったときの白い点滅はこれより優先される</summary>
	void SetBodyColor(const MyMath::Vector4& color) { bodyColor_ = color; }
	/// <summary>体の色を data の色に戻す</summary>
	void ResetBodyColor() { bodyColor_ = data_->color; }

	// --- モデル（data.model.name があるときだけ） ---
	bool HasModel() const { return model_ != nullptr; }
	/// <summary>
	/// data.model.clips の key のクリップを流す（"idle" など）。同じクリップを同じ流し方で頼んでも頭からにはならない。
	/// restart なら頭から流し直す
	/// </summary>
	void PlayClip(const std::string& key, bool loop, float speed = 1.0f, bool restart = false);
	/// <summary>今流しているクリップの再生速度を変える</summary>
	void SetClipSpeed(float speed);
	/// <summary>武器（サブメッシュ）を1つだけ出す。data.model の melee / shot / default の武器のうち、name 以外は隠す</summary>
	void ShowWeapon(const std::string& name);
	/// <summary>モデルの向き。-1（左）か +1（右）</summary>
	void SetModelFacing(float facing) { modelFacing_ = facing; }
	/// <summary>弾を出す位置（data.model.muzzleJoint のボーンの位置から、向いている側へ muzzleForward）。取れなければ false</summary>
	bool TryGetMuzzle(MyMath::Vector2& out) const;

	const EnemyData* data_ = nullptr;
	/// <summary>足元の中心</summary>
	MyMath::Vector2 position_ = { 0.0f, 0.0f };
	MyMath::Vector2 velocity_ = { 0.0f, 0.0f };

private:
	/// <summary>当たりの位置と大きさに合わせた球を置く・モデルを置く</summary>
	void UpdateTransforms();

	/// <summary>data.model.aim のときの向きを、狙う方へ回す（first なら回しきる）</summary>
	void UpdateAim(const EnemyContext* context, bool first);

	EwanEngine::WorldTransform transform_;
	EwanEngine::ObjectColor color_;
	std::unique_ptr<EwanEngine::Model> model_;
	EwanEngine::WorldTransform modelTransform_;
	float modelFacing_ = 1.0f;
	/// <summary>data.model.aim のときに、モデルの前が向いている角度（ラジアン。0 で右）</summary>
	float aimAngle_ = 0.0f;
	/// <summary>まだ一度も狙っていない（最初は回さずに向ける）</summary>
	bool isAimFresh_ = true;
	/// <summary>クリップの入っているファイル（モデルと同じ）</summary>
	std::string animationDirectory_;
	std::string animationFile_;
	int hp_ = 1;
	/// <summary>ダメージを受けてから次に受けられるまでの残りフレーム</summary>
	int hitCooldown_ = 0;
	/// <summary>当たったときに白く光らせる残りフレーム</summary>
	int flashTimer_ = 0;
	/// <summary>今の体の色（点滅していないとき）</summary>
	MyMath::Vector4 bodyColor_ = { 1.0f, 1.0f, 1.0f, 1.0f };
	bool isFinished_ = false;
	bool wasDefeated_ = false;
};

/// <summary>data の behavior に合う敵を作る</summary>
std::unique_ptr<Enemy> CreateEnemy(const EnemyData& data, const MyMath::Vector2& position);
