#include "EnemySpawner.h"

#include "Game/AI/AIBehaviorTable.h"
#include "Game/AI/AIDirector.h"
#include "Game/Battle/BulletManager.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

std::vector<EnemySpawner::PoolEntry> EnemySpawner::BuildPoolFromWaves(const WaveDirector& director) {
	// 機体IDごとに「いちばん多く必要になるウェーブ」の数を取ります。
	// ウェーブをまたいで足し上げる必要はありません。前のウェーブの機体は
	// 片付いた時点でプールへ戻っているためです
	std::unordered_map<std::string, int> peak;

	for (const WaveDefinition& wave : director.GetWaves()) {
		std::unordered_map<std::string, int> inThisWave;
		for (const WaveEntry& entry : wave.entries) {
			inThisWave[entry.machineId] += entry.count;
		}

		for (const auto& [machineId, count] : inThisWave) {
			// 同時数の上限で頭打ちになるので、それ以上は用意しても寝たままです。
			// ただし1種類しか出ないウェーブでは count のほうが小さいこともあります
			const int needed = (std::min)(count, wave.maxConcurrent);
			int& stored = peak[machineId];
			stored = (std::max)(stored, needed);
		}
	}

	std::vector<PoolEntry> pool;
	pool.reserve(peak.size());
	for (const auto& [machineId, count] : peak) {
		pool.push_back({ machineId, (std::max)(count, 1) });
	}

	// unordered_map の並びは実行ごとに変わり得ます。プールの並びは
	// AIの乱数の種の割り当てに効くので、揃えておかないと再現できません
	std::sort(pool.begin(), pool.end(), [](const PoolEntry& a, const PoolEntry& b) {
		return a.machineId < b.machineId;
	});

	return pool;
}

void EnemySpawner::Initialize(const std::vector<PoolEntry>& pool, const Wiring& wiring) {
	wiring_ = wiring;

	slots_.clear();
	active_.clear();

	size_t total = 0;
	for (const PoolEntry& entry : pool) {
		total += static_cast<size_t>((std::max)(entry.capacity, 0));
	}

	// **確保し直さないでください。** Character の実体は unique_ptr の先なので
	// vector が伸びても動きませんが、伸ばさない前提のほうが読み違えが起きません
	slots_.reserve(total);

	for (const PoolEntry& entry : pool) {
		for (int i = 0; i < entry.capacity; ++i) {
			Slot slot;
			slot.machineId = entry.machineId;

			slot.controller = std::make_unique<AIController>();
			// 種を1体ずつずらす。同じにすると全員が同じ抽選結果で揃って動きます
			const AIBehaviorTable* behavior = AIBehaviorTable::Acquire(entry.machineId);
			slot.controller->Initialize(wiring_.aiDirector, behavior, nextSeed_);
			nextSeed_ += 977u;

			slot.character = std::make_unique<Character>();
			// 寝かせておく位置。場に出ていないので当たり判定にも描画にも入りません
			slot.character->Initialize(entry.machineId, slot.controller.get(), Team::Enemy,
				{ 0.0f, 0.0f, 0.0f });

			slot.character->SetBulletManager(wiring_.bullets);
			slot.character->SetSparkEffect(wiring_.sparks);
			slot.character->SetExplosionEffect(wiring_.explosions);
			slot.character->SetMeleeTargets(wiring_.meleeTargets);

			// AI表と技表の噛み合いを見る。**2つは別々に読まれるので、ここが唯一
			// 両方を持っている場所です。** 「格闘を選べる距離 ＞ 突進が届く距離」だと、
			// 遠くから突っ込んで空を斬る敵になります（出力ウィンドウに警告が出ます）。
			// 1体目だけで足ります。同じ機体IDの枠は全部同じ表を指しています
			if (i == 0) {
				ValidateAIAgainstActions(*behavior,
					*ActionTable::Acquire(slot.character->GetSpec().actions), entry.machineId);
			}

			if (EwanEngine::Model* model = slot.character->GetModel()) {
				model->SetEnvironmentTexture(wiring_.environmentTexture);
				model->SetEnvironmentCoefficient(wiring_.environmentCoefficient);
			}

			// 噴射は機体1機につき1つ。GPUParticle が1つにつきエミッターを1本
			// 確保するので、**バーニアを持たない機体には作りません**
			if (!slot.character->GetSpec().thrusterJoint.empty()) {
				slot.thruster = std::make_unique<ThrusterEffect>();
				slot.thruster->Initialize(slot.character->GetSpec().effects);
				slot.character->SetThrusterEffect(slot.thruster.get());
			}

			slots_.push_back(std::move(slot));
		}
	}
}

bool EnemySpawner::Spawn(const SpawnRequest& request) {
	for (Slot& slot : slots_) {
		if (slot.active || slot.machineId != request.machineId) {
			continue;
		}

		// HP・ダウン値・弾数・リロード・出しかけの技まで全部戻ります。
		// 高さは機体の floatHeight へ着け直されるので、指示は水平位置だけで足ります
		slot.character->Revive(request.position);

		// **思考も戻します。** 枠は使い回されるので、前の個体の「今どう動いている最中か」が
		// そのまま次の個体に効きます。特に入力の遅延は数フレーム溜まっているので、
		// 消さないと**前の個体が撃とうとしていた1発が、湧いた直後に出ます**。
		// 乱数の続きは切らないので、湧くたびに同じ動きにはなりません
		if (slot.controller) {
			slot.controller->Reset();
		}

		slot.active = true;
		slot.defeatedFrames = 0;

		RebuildActive();
		return true;
	}

	// 空きが無い。**ウェーブ表よりプールが小さい**のが原因です。
	// 出撃指示を落とすと、湧かないまま「敵0体」でウェーブが片付きます
	return false;
}

void EnemySpawner::DespawnAll() {
	for (Slot& slot : slots_) {
		if (!slot.active) {
			continue;
		}
		if (wiring_.bullets) {
			wiring_.bullets->ClearHomingTarget(slot.character.get());
		}
		// 噴射の粒は出た場所に置き去りになるので、機体と一緒にしまう。
		// 消さないと、しまった後もそこに噴射だけが残ります
		if (slot.thruster) {
			slot.thruster->Clear();
		}
		// 鳴らし続けている音も同じ。**更新が止まるだけでは止まりません**
		if (slot.character) {
			slot.character->StopSounds();
		}
		// 攻撃権を持ったまま場を去らせない。持ち逃げされると枠が埋まったままになり、
		// 残った敵が誰も撃てなくなります
		if (slot.controller) {
			slot.controller->Reset();
		}
		slot.active = false;
		slot.defeatedFrames = 0;
	}
	RebuildActive();
}

std::vector<std::string> EnemySpawner::CollectMachineIds() const {
	std::vector<std::string> ids;
	for (const Slot& slot : slots_) {
		// プールは機体IDごとにまとまって並んでいるので、直前と違うものだけ拾えば足ります
		if (ids.empty() || ids.back() != slot.machineId) {
			ids.push_back(slot.machineId);
		}
	}
	return ids;
}

void EnemySpawner::UpdateAI(Character* player, float redLockDistance) {
	if (!player) {
		return;
	}

	const Vector3 playerCenter = player->GetCenterPosition();
	const bool playerAlive = !player->IsDefeated();

	for (Slot& slot : slots_) {
		if (!slot.active) {
			continue;
		}

		Character* enemy = slot.character.get();

		// 移動基準を自機の方向に合わせる。これで AIController の move.y が
		// 「自機へ寄る」、move.x が「自機を中心に回り込む」になる。
		// 自機のロックオン相対移動と同じ仕組みで、Locomotion 側は何も変わらない
		Vector3 toPlayer = playerCenter - enemy->GetWorldPosition();
		const float yaw = std::atan2(toPlayer.x, toPlayer.z);
		enemy->SetMoveBasisYaw(yaw);
		// ステップの向き直り用。自機の方向を教えておく
		enemy->GetLocomotion().SetLockYaw(true, yaw);

		// 射撃の狙い先。赤ロック距離の外では誘導が切れるのは自機と同じ条件
		toPlayer.y = 0.0f;
		const bool isRedLock = Length(toPlayer) <= redLockDistance;
		enemy->SetAimTarget(playerAlive ? player : nullptr, isRedLock);

		AISituation situation;
		situation.selfPosition = enemy->GetWorldPosition();
		situation.targetPosition = playerCenter;
		situation.hasTarget = playerAlive;
		situation.boostRate = enemy->GetLocomotion().GetBoostRate();
		situation.isActionLocked = enemy->GetLocomotion().IsActionLocked();
		situation.isDefeated = enemy->IsDefeated();
		slot.controller->SetSituation(situation);
	}
}

void EnemySpawner::Update(const Camera& camera) {
	for (Slot& slot : slots_) {
		if (!slot.active) {
			continue;
		}
		slot.character->Update(camera);

		if (slot.character->IsDefeated()) {
			++slot.defeatedFrames;
		}
	}
}

void EnemySpawner::UpdateThrusters() {
	for (Slot& slot : slots_) {
		// 寝ている機体の噴射は進めません。出ていないところで煙が出ます
		if (!slot.active || !slot.thruster) {
			continue;
		}
		slot.thruster->Update();
	}
}

void EnemySpawner::Draw(const Camera& camera) {
	for (Slot& slot : slots_) {
		if (!slot.active) {
			continue;
		}
		// 撃破済みは Character::Draw 側が IsVisible で弾きます
		slot.character->Draw(camera);
	}
}

void EnemySpawner::DrawThrusters(const Camera& camera) {
	for (Slot& slot : slots_) {
		if (!slot.active || !slot.thruster) {
			continue;
		}
		slot.thruster->Draw(camera);
	}
}

int EnemySpawner::RecycleDefeated() {
	int recycled = 0;

	for (Slot& slot : slots_) {
		if (!slot.active || !slot.character->IsDefeated()) {
			continue;
		}
		if (slot.defeatedFrames < recycleDelayFrames_) {
			continue;
		}

		// **枠を返す前に必ず切ります。** 枠は使い回されるので、誘導先の生ポインタを
		// 残したままにすると、次に湧いた別の敵へ弾が吸い込まれます
		if (wiring_.bullets) {
			wiring_.bullets->ClearHomingTarget(slot.character.get());
		}
		// 鳴らし続けている音も切る。**更新が止まるだけでは止まりません**
		if (slot.character) {
			slot.character->StopSounds();
		}
		// 攻撃権も返させる。撃破された個体が握ったままだと、その枠は次に湧くまで
		// 埋まったままで、生き残った敵が撃てなくなります
		if (slot.controller) {
			slot.controller->Reset();
		}

		slot.active = false;
		slot.defeatedFrames = 0;
		++recycled;
	}

	if (recycled > 0) {
		RebuildActive();
	}
	return recycled;
}

void EnemySpawner::RebuildActive() {
	active_.clear();
	active_.reserve(slots_.size());
	for (Slot& slot : slots_) {
		if (slot.active) {
			active_.push_back(slot.character.get());
		}
	}
}

int EnemySpawner::GetAliveCount() const {
	int alive = 0;
	for (const Character* character : active_) {
		if (character && !character->IsDefeated()) {
			++alive;
		}
	}
	return alive;
}

void EnemySpawner::CollectPositions(std::vector<Vector3>& out) const {
	for (const Character* character : active_) {
		if (character && !character->IsDefeated()) {
			out.push_back(character->GetWorldPosition());
		}
	}
}

int EnemySpawner::DrawImGui(const Vector3& viewerPosition, float viewerYaw) {
	int spawned = 0;
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	if (ImGui::CollapsingHeader("Enemy Pool")) {
		ImGui::Text("Active %d / %d  (alive %d)",
			static_cast<int>(active_.size()), static_cast<int>(slots_.size()), GetAliveCount());
		ImGui::DragInt("Recycle Delay (F)", &recycleDelayFrames_, 1, 0, 300);

		// --- ウェーブを待たずに1体出す ---
		// 銃口やバーニアの位置合わせは、その機体が目の前にいないと始まりません。
		// 3波目まで進めなくても呼び出せるようにしてあります
		ImGui::SeparatorText("Spawn for tuning");
		ImGui::DragFloat("Distance", &debugSpawnDistance_, 1.0f, 5.0f, 120.0f);

		std::string previous;
		for (Slot& slot : slots_) {
			// 同じ機体IDのボタンを枠の数だけ並べても意味がない
			if (slot.machineId == previous) {
				continue;
			}
			previous = slot.machineId;

			ImGui::PushID(slot.machineId.c_str());
			if (ImGui::Button(slot.machineId.c_str())) {
				SpawnRequest request;
				request.machineId = slot.machineId;
				// 自機の正面へ置く。高さは Revive が機体の floatHeight へ着け直す
				request.position = {
					viewerPosition.x + std::sin(viewerYaw) * debugSpawnDistance_,
					0.0f,
					viewerPosition.z + std::cos(viewerYaw) * debugSpawnDistance_,
				};
				if (Spawn(request)) {
					++spawned;
				}
			}
			ImGui::PopID();
			ImGui::SameLine();
		}
		ImGui::NewLine();

		ImGui::SeparatorText("Slots");
		for (size_t i = 0; i < slots_.size(); ++i) {
			const Slot& slot = slots_[i];
			const char* state = !slot.active ? "idle"
				: (slot.character->IsDefeated() ? "dying" : "fighting");
			ImGui::Text("%2d  %-16s %s", static_cast<int>(i), slot.machineId.c_str(), state);
		}
	}

	// 個体ごとの中身。AIは「今どの帯にいて何を選んだか」が見えないと調整できない
	int shown = 0;
	for (Slot& slot : slots_) {
		if (!slot.active) {
			continue;
		}
		const std::string label = "Enemy " + std::to_string(shown++);
		slot.controller->DrawImGui((label + " AI").c_str());
		slot.character->DrawImGui(label.c_str());
	}
#else
	(void)viewerPosition;
	(void)viewerYaw;
#endif
	return spawned;
}
