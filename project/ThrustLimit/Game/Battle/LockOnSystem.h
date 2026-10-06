#pragma once
#include "EwanEngine.h"
#include "Game/Character/InputCommand.h"
#include <vector>

class Character;

/// <summary>
/// ロックオン対象の選定と切り替えを行うシステム。
/// </summary>
/// <remarks>
/// 1v多数では「今どれを見ているか」がゲーム性の中心になるため、
/// 対象選定を Character から切り離して独立させています。
///
/// ここが出力する「自機→対象の向き」を Locomotion::SetMoveBasisYaw に流すと、
/// 前後左右が対象基準になる（EXVSの相対移動）。
/// </remarks>
class LockOnSystem {
public:
	/// <summary>調整値</summary>
	struct Parameters {
		/// <summary>赤ロックとみなす距離。これより遠いと緑ロック扱い</summary>
		float redLockDistance = 90.0f;
		/// <summary>これより遠い相手はそもそも候補に入れない</summary>
		float searchDistance = 400.0f;
		/// <summary>スコアの距離項の重み。上げるほど「近い敵」を優先する</summary>
		float distanceWeight = 0.004f;
	};

	void Initialize(const Character* owner);

	/// <summary>ロック候補を差し替えます（撃破や増援のたびに呼び直す想定）。</summary>
	void SetCandidates(const std::vector<Character*>& candidates);

	/// <summary>
	/// 対象の維持・自動選定・手動切り替えを処理します。
	/// </summary>
	/// <param name="command">targetSwitchTrigger を見ます</param>
	/// <param name="camera">画面中心からの角度を測るのに使います</param>
	void Update(const InputCommand& command, const EwanEngine::Camera& camera);

	Character* GetTarget() const { return target_; }
	bool HasTarget() const { return target_ != nullptr; }

	/// <summary>自機から対象へ向かう向き（ラジアン）。対象が無い場合は最後の値を保持します。</summary>
	float GetTargetYaw() const { return targetYaw_; }
	float GetTargetDistance() const { return targetDistance_; }

	/// <summary>赤ロック距離内か。M2で射撃の誘導可否に使います。</summary>
	bool IsRedLock() const { return target_ != nullptr && targetDistance_ <= parameters_.redLockDistance; }

	const std::vector<Character*>& GetCandidates() const { return candidates_; }

	Parameters& GetParameters() { return parameters_; }

	void DrawImGui();

private:
	/// <summary>スコアを計算します。小さいほど「狙いたい相手」です。</summary>
	float EvaluateScore(const Character* candidate, const EwanEngine::Camera& camera) const;

	/// <summary>候補をスコア順に並べて返します。</summary>
	std::vector<Character*> SortByScore(const EwanEngine::Camera& camera) const;

	/// <summary>対象への向きと距離を計算し直します。</summary>
	void UpdateTargetInfo();

	Parameters parameters_;

	const Character* owner_ = nullptr;
	std::vector<Character*> candidates_;
	Character* target_ = nullptr;

	float targetYaw_ = 0.0f;
	float targetDistance_ = 0.0f;
};
