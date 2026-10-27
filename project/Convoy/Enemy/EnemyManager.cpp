#include "EnemyManager.h"
#include "CameraView.h"
#include "Player.h"
#include "PlayerLevel.h"
#include "Sound/SoundPlayer.h"
#include "Stage.h"
#include <algorithm>
#include <cmath>
#include <set>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr const char* kTablePath = "resources/enemies/enemies.json";

	/// <summary>中心と半分の大きさで表した四角どうしが重なっているか</summary>
	bool Overlaps(const Vector2& centerA, const Vector2& halfA, const Vector2& centerB, const Vector2& halfB) {
		return std::fabs(centerA.x - centerB.x) < halfA.x + halfB.x
			&& std::fabs(centerA.y - centerB.y) < halfA.y + halfB.y;
	}
}

void EnemyManager::Initialize() {
	table_.Load(kTablePath);

	enemyModel_ = Model::CreateSphere();
	// 敵の弾はオレンジ〜赤のエネルギー弾（プレイヤーの青と見分けられるように）
	bulletVisual_.Initialize({
		{ 1.0f, 0.95f, 0.8f, 1.0f },
		{ 1.0f, 0.45f, 0.1f, 0.9f },
		{ 1.0f, 0.15f, 0.05f, 0.4f },
		{ 1.0f, 0.4f, 0.1f, 0.5f },
	});
	for (Bullet& bullet : bullets_) {
		bullet.orb.Initialize();
		bullet.lifeTimer = 0;
	}
}

void EnemyManager::Retire(std::unique_ptr<Enemy> enemy) {
	if (!enemy) {
		return;
	}
	// 片付けたフレームの描画（1回目）ではまだ命令が GPU に渡っていない。
	// エンジンは描画のたびに GPU を待ち終えるので、2回目の描画の頭なら捨ててよい
	retired_.push_back({ std::move(enemy), 2 });
}

template <typename Predicate>
void EnemyManager::RetireIf(Predicate finished) {
	auto keep = enemies_.begin();
	for (auto it = enemies_.begin(); it != enemies_.end(); ++it) {
		if (finished(**it)) {
			Retire(std::move(*it));
		} else {
			if (keep != it) {
				*keep = std::move(*it);
			}
			++keep;
		}
	}
	enemies_.erase(keep, enemies_.end());
}

void EnemyManager::RetireAll() {
	for (std::unique_ptr<Enemy>& enemy : enemies_) {
		Retire(std::move(enemy));
	}
	enemies_.clear();
}

void EnemyManager::ReleaseRetired() {
	for (RetiredEnemy& retired : retired_) {
		--retired.drawsLeft;
	}
	retired_.erase(std::remove_if(retired_.begin(), retired_.end(),
		[](const RetiredEnemy& retired) { return retired.drawsLeft <= 0; }), retired_.end());
}

void EnemyManager::Reset(const Stage& stage) {
	isBossDefeated_ = false;
	RetireAll();
	pendingShots_.clear();
	for (Bullet& bullet : bullets_) {
		bullet.lifeTimer = 0;
	}

	spawns_.clear();
	std::set<std::string> warned;
	for (const Stage::EnemySpawn& spawn : stage.GetEnemySpawns()) {
		// 表に無い種類は出さない（同じ名前で何度も言わないよう1回だけ知らせる）
		if (!table_.Find(spawn.type)) {
			if (warned.insert(spawn.type).second) {
				OutputDebugStringA(("[EnemyManager] unknown enemy type '" + spawn.type + "' in stage. add it to " + kTablePath + "\n").c_str());
			}
			continue;
		}
		spawns_.push_back({ spawn.type, spawn.position, false });
	}
}

void EnemyManager::SpawnEnemies(EnemyContext& context) {
	for (Spawn& spawn : spawns_) {
		if (spawn.hasSpawned) {
			continue;
		}
		if (spawn.position.x < context.view.left - spawnMargin_ || spawn.position.x > context.view.right + spawnMargin_) {
			continue;
		}
		spawn.hasSpawned = true;
		// 表を読み直して種類が消えていることがある
		const EnemyData* data = table_.Find(spawn.type);
		if (!data) {
			continue;
		}
		std::unique_ptr<Enemy> enemy = CreateEnemy(*data, spawn.position);
		enemy->OnSpawn(context);
		enemies_.push_back(std::move(enemy));
	}
}

void EnemyManager::FireShots() {
	for (const EnemyShot& shot : pendingShots_) {
		for (Bullet& bullet : bullets_) {
			if (bullet.IsActive()) {
				continue;
			}
			bullet.position = shot.position;
			bullet.velocity = shot.velocity;
			bullet.damage = shot.damage;
			bullet.lifeTimer = bulletLifeFrames_;
			bullet.orb.Reset({ shot.position.x, shot.position.y, 0.0f });
			SoundPlayer::GetInstance()->Play("se_enemy_shot");
			break;
		}
		// 枠が全部埋まっていたら、その弾は出さない
	}
	pendingShots_.clear();
}

void EnemyManager::UpdateBullets(const Stage& stage) {
	for (Bullet& bullet : bullets_) {
		if (!bullet.IsActive()) {
			continue;
		}
		bullet.position += bullet.velocity;
		--bullet.lifeTimer;
		// ブロックに当たったら消える
		if (stage.IsSolidAt({ bullet.position.x, bullet.position.y, 0.0f })) {
			bullet.lifeTimer = 0;
			continue;
		}
		bullet.orb.Update({ bullet.position.x, bullet.position.y, 0.0f }, bulletRadius_, bulletVisual_.look);
	}
}

void EnemyManager::ResolveHits(Player& player, const PlayerLevel& level) {
	const Vector2 playerCenter = player.GetCenter();
	const Vector2& playerHalf = player.GetHalfSize();

	for (std::unique_ptr<Enemy>& enemy : enemies_) {
		if (enemy->IsFinished()) {
			continue;
		}
		const Vector2 enemyCenter = enemy->GetCenter();
		const Vector2& enemyHalf = enemy->GetHalfSize();

		// --- プレイヤーの弾 → 敵。ダメージを与えられたときだけ弾が消える（当たった直後の敵はすり抜ける） ---
		for (PlayerBullet& bullet : player.GetBullets()) {
			if (!bullet.IsActive() || !enemy->CanBeHit()) {
				continue;
			}
			const Vector3& position = bullet.GetPosition();
			const float radius = bullet.GetRadius();
			if (Overlaps({ position.x, position.y }, { radius, radius }, enemyCenter, enemyHalf)) {
				enemy->TakeDamage(level.GetBulletDamage());
				bullet.Deactivate();
			}
		}
		if (enemy->IsFinished()) {
			continue;
		}

		// --- 敵の攻撃の当たり（ボスの近接攻撃・衝撃波など）→ プレイヤー。体とは別に見る。当たりの中心と反対側へ弾かれる ---
		attackBoxes_.clear();
		enemy->CollectAttackBoxes(attackBoxes_);
		for (const EnemyAttackBox& attack : attackBoxes_) {
			if (Overlaps(playerCenter, playerHalf, attack.center, attack.halfSize)) {
				player.TakeDamage(attack.damage, attack.center.x);
			}
		}

		// --- 体どうし。突進中ならこちらが攻撃、そうでなければプレイヤーがダメージ ---
		if (Overlaps(playerCenter, playerHalf, enemyCenter, enemyHalf)) {
			if (player.IsRushing()) {
				enemy->TakeDamage(level.GetRushDamage());
				// 倒しきれなかった相手には突き抜けずに弾き返される（一撃で倒れる雑魚は突き抜ける）
				if (!enemy->IsFinished()) {
					player.BounceFromRush(enemyCenter.x);
				}
			} else {
				player.TakeDamage(enemy->GetContactDamage(), enemyCenter.x);
			}
		}
	}

	// --- 敵の弾 → プレイヤー。無敵のあいだはすり抜ける ---
	for (Bullet& bullet : bullets_) {
		if (!bullet.IsActive() || player.IsInvincible()) {
			continue;
		}
		if (Overlaps(bullet.position, { bulletRadius_, bulletRadius_ }, playerCenter, playerHalf)) {
			player.TakeDamage(bullet.damage, bullet.position.x);
			bullet.lifeTimer = 0;
		}
	}
}

void EnemyManager::Update(const Stage& stage, Player& player, PlayerLevel& level, const Camera& camera) {
	EnemyContext context{ stage, player, GetCameraView(camera), pendingShots_, camera };

	SpawnEnemies(context);

	for (std::unique_ptr<Enemy>& enemy : enemies_) {
		enemy->Update(context);
		enemy->UpdateCommon(context);
	}
	// 去った・落ちた敵と、画面から大きく離れた敵を片付ける（ボスは離れても消さない）
	RetireIf([&](const Enemy& enemy) {
		const float x = enemy.GetPosition().x;
		const bool isFarAway = !enemy.IsBoss() && (x < context.view.left - despawnMargin_ || x > context.view.right + despawnMargin_);
		return enemy.IsFinished() || isFarAway;
	});

	FireShots();
	UpdateBullets(stage);
	ResolveHits(player, level);

	// 当たり判定で倒れた敵を片付ける。倒した分の経験値をプレイヤーに入れる
	for (const std::unique_ptr<Enemy>& enemy : enemies_) {
		if (!enemy->WasDefeated()) {
			continue;
		}
		level.AddExp(enemy->GetExp());
		if (enemy->IsBoss()) {
			isBossDefeated_ = true;
		}
	}
	RetireIf([](const Enemy& enemy) { return enemy.IsFinished(); });
}

void EnemyManager::Draw(const Camera& camera) {
	ReleaseRetired();
	Model::PreDraw();
	for (std::unique_ptr<Enemy>& enemy : enemies_) {
		enemy->Draw(*enemyModel_, camera);
		enemy->DrawExtra(*enemyModel_, camera);
	}
	Model::PostDraw();
}

void EnemyManager::DrawEffects(const Camera& camera) {
	Model::PreDraw();
	for (const std::unique_ptr<Enemy>& enemy : enemies_) {
		enemy->DrawEffects(camera);
	}
	for (Bullet& bullet : bullets_) {
		if (bullet.IsActive()) {
			bullet.orb.Draw(bulletVisual_.look, camera);
		}
	}
	Model::PostDraw();
}

bool EnemyManager::GetBossHpRate(float& rate) const {
	for (const std::unique_ptr<Enemy>& enemy : enemies_) {
		if (enemy->IsBoss()) {
			rate = enemy->GetHpRate();
			return true;
		}
	}
	return false;
}

void EnemyManager::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Enemies");
	int activeBullets = 0;
	for (const Bullet& bullet : bullets_) {
		activeBullets += bullet.IsActive() ? 1 : 0;
	}
	int waiting = 0;
	for (const Spawn& spawn : spawns_) {
		waiting += spawn.hasSpawned ? 0 : 1;
	}
	ImGui::Text("alive = %d  waiting = %d  bullets = %d", static_cast<int>(enemies_.size()), waiting, activeBullets);
	float bossRate = 0.0f;
	if (GetBossHpRate(bossRate)) {
		ImGui::Text("boss hp = %.0f%%", bossRate * 100.0f);
	}
	ImGui::Text("boss defeated = %d", isBossDefeated_ ? 1 : 0);
	ImGui::DragFloat("Spawn margin", &spawnMargin_, 0.1f, 0.0f, 20.0f);
	ImGui::DragFloat("Despawn margin", &despawnMargin_, 0.1f, 0.0f, 50.0f);
	ImGui::DragFloat("Bullet radius", &bulletRadius_, 0.01f, 0.05f, 2.0f);
	ImGui::DragInt("Bullet life", &bulletLifeFrames_, 1, 1, 600);
	bulletVisual_.DrawImGui("Bullet look");
	if (ImGui::Button("Reload enemies.json")) {
		// 出ている敵は古い表の中を指しているので、表を読み直す前に全部片付け、置き場所から出し直す
		RetireAll();
		pendingShots_.clear();
		for (Bullet& bullet : bullets_) {
			bullet.lifeTimer = 0;
		}
		for (Spawn& spawn : spawns_) {
			spawn.hasSpawned = false;
		}
		table_.Load(kTablePath);
	}
	ImGui::SetItemTooltip("Removes all enemies and spawns them again with the new values.");
	ImGui::End();
#endif
}
