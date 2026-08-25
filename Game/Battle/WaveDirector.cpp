#include "WaveDirector.h"

#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <numbers>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using json = nlohmann::json;
using namespace MyMath;

namespace {
	constexpr float kPi = std::numbers::pi_v<float>;

	void Warn(const std::string& message) {
		OutputDebugStringA(("[WaveDirector] " + message + "\n").c_str());
	}

	/// <summary>キーが無ければ既定値を残す</summary>
	template <typename T>
	void ReadTo(const json& node, const char* key, T& target) {
		auto found = node.find(key);
		if (found != node.end() && !found->is_null()) {
			target = found->get<T>();
		}
	}
}

void WaveDirector::LoadDefaults() {
	// JSONが無くても遊べる形にしておく。3種類を段階的に混ぜる並びで、
	// 「増える → 混ざる → 詰められる」が順に来るようにしてある
	waves_.clear();

	{
		WaveDefinition wave;
		wave.name = "Drones";
		wave.entries.push_back({ "Mark.09", 3, 0, 30 });
		wave.maxConcurrent = 3;
		wave.rangedTokens = 1;
		wave.meleeTokens = 1;
		waves_.push_back(wave);
	}
	{
		WaveDefinition wave;
		wave.name = "Mixed";
		wave.entries.push_back({ "Mark.09", 3, 0, 30 });
		wave.entries.push_back({ "OO_Frame_Enemy", 1, 120, 30 });
		wave.maxConcurrent = 4;
		wave.rangedTokens = 2;
		wave.meleeTokens = 1;
		waves_.push_back(wave);
	}
	{
		WaveDefinition wave;
		wave.name = "Assault";
		wave.entries.push_back({ "OO_Frame_Enemy", 3, 0, 45 });
		wave.entries.push_back({ "Mark.09", 2, 90, 30 });
		wave.maxConcurrent = 4;
		wave.rangedTokens = 3;
		wave.meleeTokens = 2;
		waves_.push_back(wave);
	}
}

bool WaveDirector::Load(const std::string& filePath) {
	LoadDefaults();

	std::ifstream file(filePath);
	if (!file.is_open()) {
		Warn("open failed, using defaults: " + filePath);
		return false;
	}

	json root;
	try {
		file >> root;
	} catch (const json::exception& e) {
		Warn("parse failed (" + std::string(e.what()) + "): " + filePath);
		return false;
	}

	auto wavesNode = root.find("waves");
	if (wavesNode == root.end() || !wavesNode->is_array() || wavesNode->empty()) {
		// ウェーブが1つも無い表を通すと、開始した瞬間に全滅扱いで勝ちます。
		// 既定表のまま動かしたほうが原因に気づけます
		Warn("no waves in file, using defaults: " + filePath);
		return false;
	}

	std::vector<WaveDefinition> loaded;
	for (const json& waveNode : *wavesNode) {
		WaveDefinition wave;
		ReadTo(waveNode, "name", wave.name);
		ReadTo(waveNode, "maxConcurrent", wave.maxConcurrent);
		ReadTo(waveNode, "clearRemaining", wave.clearRemaining);
		ReadTo(waveNode, "rangedTokens", wave.rangedTokens);
		ReadTo(waveNode, "meleeTokens", wave.meleeTokens);

		auto entriesNode = waveNode.find("entries");
		if (entriesNode != waveNode.end() && entriesNode->is_array()) {
			for (const json& entryNode : *entriesNode) {
				WaveEntry entry;
				ReadTo(entryNode, "machineId", entry.machineId);
				ReadTo(entryNode, "count", entry.count);
				ReadTo(entryNode, "delayFrames", entry.delayFrames);
				ReadTo(entryNode, "intervalFrames", entry.intervalFrames);

				if (entry.machineId.empty() || entry.count <= 0) {
					Warn("skipped an entry with no machineId or count <= 0");
					continue;
				}
				wave.entries.push_back(entry);
			}
		}

		// 同時数が0だと誰も出せないまま止まります。1体は出せるようにしておく
		wave.maxConcurrent = (std::max)(wave.maxConcurrent, 1);
		wave.clearRemaining = (std::max)(wave.clearRemaining, 0);

		loaded.push_back(wave);
	}

	if (loaded.empty()) {
		Warn("every wave was rejected, using defaults: " + filePath);
		return false;
	}

	waves_ = std::move(loaded);

	// 湧き位置。ウェーブ表と同じファイルに置いておく（フィールドの広さと一組で調整するため）
	auto placementNode = root.find("placement");
	if (placementNode != root.end() && placementNode->is_object()) {
		ReadTo(*placementNode, "minDistance", placement_.minDistance);
		ReadTo(*placementNode, "maxDistance", placement_.maxDistance);
		ReadTo(*placementNode, "fieldRadius", placement_.fieldRadius);
		ReadTo(*placementNode, "fieldMargin", placement_.fieldMargin);
		ReadTo(*placementNode, "separation", placement_.separation);
		ReadTo(*placementNode, "placementTries", placement_.placementTries);

		// 最小が最大を超えていると距離の抽選が壊れます
		if (placement_.maxDistance < placement_.minDistance) {
			Warn("maxDistance < minDistance, swapped");
			std::swap(placement_.minDistance, placement_.maxDistance);
		}
		placement_.placementTries = (std::max)(placement_.placementTries, 1);
	}

	ReadTo(root, "prepareFrames", prepareFrames_);
	ReadTo(root, "clearedFrames", clearedFrames_);
	return true;
}

void WaveDirector::Initialize(uint32_t randomSeed) {
	if (waves_.empty()) {
		LoadDefaults();
	}

	seed_ = randomSeed;
	random_.seed(randomSeed);

	queue_.clear();
	spawnRequests_.clear();

	waveIndex_ = 0;
	phase_ = Phase::Prepare;
	phaseFrame_ = 0;
	waveFrame_ = 0;
}

void WaveDirector::BeginWave(int index) {
	queue_.clear();
	waveFrame_ = 0;

	if (index < 0 || index >= static_cast<int>(waves_.size())) {
		return;
	}

	const WaveDefinition& wave = waves_[static_cast<size_t>(index)];
	for (const WaveEntry& entry : wave.entries) {
		for (int i = 0; i < entry.count; ++i) {
			PendingSpawn pending;
			pending.machineId = entry.machineId;
			pending.spawnAtFrame = entry.delayFrames + entry.intervalFrames * i;
			queue_.push_back(pending);
		}
	}

	// 出す順に並べ替えます。**これが無いと、遅い行が先頭に来たときに後ろが出られません**
	// （先頭がまだ出せないだけで、その後ろを見に行かないため）。
	// 同じフレームどうしは書いた順のままにしたいので stable_sort です
	std::stable_sort(queue_.begin(), queue_.end(),
		[](const PendingSpawn& a, const PendingSpawn& b) {
			return a.spawnAtFrame < b.spawnAtFrame;
		});
}

void WaveDirector::Update(const WaveSituation& situation) {
	// 前のフレームの指示は持ち越さない。実行したかどうかは呼ぶ側の責任
	spawnRequests_.clear();

	if (IsFinished()) {
		return;
	}

	// 残機は無いので、自機が落ちた時点で負けが確定します。
	// 勝った後に落ちても負けにはしません（上の IsFinished で抜けています）
	if (!situation.isPlayerAlive) {
		phase_ = Phase::Failed;
		phaseFrame_ = 0;
		return;
	}

	switch (phase_) {
	case Phase::Prepare: {
		++phaseFrame_;
		if (phaseFrame_ < prepareFrames_) {
			break;
		}
		if (waveIndex_ >= static_cast<int>(waves_.size())) {
			phase_ = Phase::AllClear;
			phaseFrame_ = 0;
			break;
		}
		BeginWave(waveIndex_);
		phase_ = Phase::Fighting;
		phaseFrame_ = 0;
		break;
	}

	case Phase::Fighting: {
		++phaseFrame_;
		++waveFrame_;

		const WaveDefinition& wave = waves_[static_cast<size_t>(waveIndex_)];

		// このフレームに湧かせる場所。同じフレームに2体出すときに重ならないよう、
		// 決めたそばから候補へ足していく
		std::vector<Vector3> placed = situation.occupied;

		while (!queue_.empty()) {
			// 同時数の上限。まだ実行されていない今フレームの指示も数に入れる
			int onField = situation.aliveEnemies + static_cast<int>(spawnRequests_.size());
			if (onField >= wave.maxConcurrent) {
				break;
			}
			// 並べ替え済みなので、先頭が出せないなら後ろも出せない
			if (queue_.front().spawnAtFrame > waveFrame_) {
				break;
			}

			SpawnRequest request;
			request.machineId = queue_.front().machineId;
			request.position = PickSpawnPosition(situation, placed);

			placed.push_back(request.position);
			spawnRequests_.push_back(request);
			queue_.erase(queue_.begin());
		}

		// 片付いたかの判定。
		//
		// **このフレームに出撃指示を出しているあいだは判定しません。**
		// 指示はまだ実行されておらず aliveEnemies に出てこないので、
		// 最後の1体を出したフレームで「敵0体」を見て勝ってしまいます
		if (queue_.empty() && spawnRequests_.empty() &&
			situation.aliveEnemies <= wave.clearRemaining) {
			phase_ = Phase::Cleared;
			phaseFrame_ = 0;
		}
		break;
	}

	case Phase::Cleared: {
		++phaseFrame_;
		if (phaseFrame_ < clearedFrames_) {
			break;
		}
		++waveIndex_;
		if (waveIndex_ >= static_cast<int>(waves_.size())) {
			phase_ = Phase::AllClear;
		} else {
			phase_ = Phase::Prepare;
		}
		phaseFrame_ = 0;
		break;
	}

	case Phase::AllClear:
	case Phase::Failed:
		break;
	}
}

Vector3 WaveDirector::PickSpawnPosition(const WaveSituation& situation,
	const std::vector<Vector3>& alreadyPlaced) {

	std::uniform_real_distribution<float> angleDistribution(0.0f, kPi * 2.0f);
	std::uniform_real_distribution<float> rangeDistribution(
		placement_.minDistance, placement_.maxDistance);

	// 乱数は角度と距離で1回ずつ。**探索では引き直しません。**
	// 引き直すと消費数が状況で変わって、種を固定しても同じ配置になりません
	const float baseAngle = angleDistribution(random_);
	const float distance = rangeDistribution(random_);

	const int tries = (std::max)(placement_.placementTries, 1);
	const float step = kPi * 2.0f / static_cast<float>(tries);
	const float fieldLimit = (std::max)(placement_.fieldRadius - placement_.fieldMargin, 0.0f);
	const float separationSquared = placement_.separation * placement_.separation;

	Vector3 lastCandidate = situation.playerPosition;
	bool hasInsideField = false;
	Vector3 insideFieldCandidate = situation.playerPosition;

	for (int i = 0; i < tries; ++i) {
		const float angle = baseAngle + step * static_cast<float>(i);

		Vector3 candidate;
		candidate.x = situation.playerPosition.x + std::sin(angle) * distance;
		candidate.y = 0.0f; // 高さは Locomotion::Revive が機体の浮遊高度へ着け直す
		candidate.z = situation.playerPosition.z + std::cos(angle) * distance;
		lastCandidate = candidate;

		// フィールドの外は却下。引き戻すと自機との距離が変わってしまうので、
		// 角度を回して内側を向いている方向を探すほうが素直
		const float toCenterX = candidate.x - placement_.fieldCenter.x;
		const float toCenterZ = candidate.z - placement_.fieldCenter.z;
		if (toCenterX * toCenterX + toCenterZ * toCenterZ > fieldLimit * fieldLimit) {
			continue;
		}

		if (!hasInsideField) {
			hasInsideField = true;
			insideFieldCandidate = candidate;
		}

		// 既にいる機体と離れているか。重なって湧くと押し合いが弾き飛ばす
		bool tooClose = false;
		for (const Vector3& other : alreadyPlaced) {
			const float dx = candidate.x - other.x;
			const float dz = candidate.z - other.z;
			if (dx * dx + dz * dz < separationSquared) {
				tooClose = true;
				break;
			}
		}
		if (tooClose) {
			continue;
		}

		return candidate;
	}

	// 空きが見つからなかった。**出撃そのものは取り消しません**（列が詰まって進行が止まるため）。
	// フィールドの内側に入る候補があればそれを、無ければ最後に試した場所を返します。
	// 多少重なっても押し合いが数フレームで解きますし、外へ出ていても制限が押し戻します
	return hasInsideField ? insideFieldCandidate : lastCandidate;
}

int WaveDirector::GetRangedTokens() const {
	if (waves_.empty() || waveIndex_ >= static_cast<int>(waves_.size())) {
		return 2;
	}
	return waves_[static_cast<size_t>(waveIndex_)].rangedTokens;
}

int WaveDirector::GetMeleeTokens() const {
	if (waves_.empty() || waveIndex_ >= static_cast<int>(waves_.size())) {
		return 1;
	}
	return waves_[static_cast<size_t>(waveIndex_)].meleeTokens;
}

void WaveDirector::DrawImGui() {
#ifdef _DEBUG
	if (!ImGui::CollapsingHeader("Wave Director")) {
		return;
	}

	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	const char* phaseText = "?";
	switch (phase_) {
	case Phase::Prepare:  phaseText = "Prepare";  break;
	case Phase::Fighting: phaseText = "Fighting"; break;
	case Phase::Cleared:  phaseText = "Cleared";  break;
	case Phase::AllClear: phaseText = "ALL CLEAR"; break;
	case Phase::Failed:   phaseText = "FAILED";   break;
	}

	const char* waveName = "-";
	if (waveIndex_ < static_cast<int>(waves_.size())) {
		waveName = waves_[static_cast<size_t>(waveIndex_)].name.c_str();
	}

	ImGui::Text("Wave  : %d / %d  \"%s\"", waveIndex_ + 1, GetWaveCount(), waveName);
	ImGui::Text("Phase : %s (%d F)", phaseText, phaseFrame_);
	ImGui::Text("Queued: %d", GetPendingCount());
	ImGui::Text("Tokens: ranged %d / melee %d", GetRangedTokens(), GetMeleeTokens());

	ImGui::SeparatorText("Spawn Placement");
	ImGui::DragFloat("Min Distance", &placement_.minDistance, 1.0f, 0.0f, 300.0f);
	ImGui::DragFloat("Max Distance", &placement_.maxDistance, 1.0f, 0.0f, 300.0f);
	ImGui::DragFloat("Separation", &placement_.separation, 0.5f, 0.0f, 60.0f);
	ImGui::DragFloat("Field Margin", &placement_.fieldMargin, 1.0f, 0.0f, 100.0f);

	ImGui::SeparatorText("Pacing");
	ImGui::DragInt("Prepare (F)", &prepareFrames_, 1, 0, 600);
	ImGui::DragInt("Cleared (F)", &clearedFrames_, 1, 0, 600);

	if (ImGui::Button("Restart Stage")) {
		Initialize(seed_);
	}
	ImGui::SameLine();
	if (ImGui::Button("Skip Wave")) {
		// 出撃待ちを捨てて片付いた扱いにする。後ろのウェーブを確かめるため
		queue_.clear();
		phase_ = Phase::Cleared;
		phaseFrame_ = 0;
	}
#endif
}
