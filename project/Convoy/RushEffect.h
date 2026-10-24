#pragma once
#include "EwanEngine.h"
#include <array>
#include <memory>
#include <random>

/// <summary>
/// 乗り物形態の突進の演出。どれも加算合成で光らせる。
/// </summary>
/// <remarks>
/// - 残像: 車の姿（プレイヤーのモデル）を、少し前の位置に青く光らせて並べる
/// - 前の光の盾: 車の前に脈打つ光の膜（突進中は無敵で、ぶつかって攻撃していることを見せる）
/// - 流れる線: 車のまわりに出て、その場に残って薄れていく細い光（車が追い越していくので速さに見える）
/// - 出だしの光: 突進を始めた瞬間に、車の後ろで光がはじける
/// 突進が終わったら新しく出すのをやめ、残っているものは薄れて消える。
/// </remarks>
class RushEffect {
public:
	void Initialize();

	/// <summary>突進を始めたときに呼ぶ（出だしの光）</summary>
	void Start(const MyMath::Vector2& center, float facing);

	/// <summary>
	/// 1フレーム進める。isRushing のあいだだけ残像・線・盾を出す。
	/// modelTransform はプレイヤーのモデルの置き場所（残像はその姿を少し前の位置に描く）
	/// </summary>
	void Update(bool isRushing, const MyMath::Vector2& center, const MyMath::Vector2& halfSize, float facing,
		const EwanEngine::WorldTransform& modelTransform);

	/// <summary>playerModel は残像に使う（一時的に加算合成に切り替えて描く）</summary>
	void Draw(EwanEngine::Model& playerModel, const EwanEngine::Camera& camera);

	void DrawImGui();

private:
	static constexpr int kGhostCount = 4;
	/// <summary>残像どうしの間隔（何フレーム前の位置か）</summary>
	static constexpr int kGhostSpacing = 2;
	static constexpr int kHistory = kGhostCount * kGhostSpacing + 1;
	static constexpr int kLineCount = 16;

	struct Line {
		EwanEngine::WorldTransform transform;
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
		float length = 1.0f;
		int lifeTimer = 0;
		int lifeFrames = 1;
	};

	/// <summary>光の球を置く（scale は半径。x・y・z 別々）</summary>
	static void Place(EwanEngine::WorldTransform& transform, const MyMath::Vector3& position, const MyMath::Vector3& scale);

	void SpawnLine(const MyMath::Vector2& center, const MyMath::Vector2& halfSize, float facing);

	std::unique_ptr<EwanEngine::Model> glowModel_;

	// --- 残像 ---
	/// <summary>これまでのモデルの置き場所（位置と向き）。history_[0] が1フレーム前</summary>
	std::array<MyMath::Vector3, kHistory> historyPosition_{};
	std::array<MyMath::Vector3, kHistory> historyRotation_{};
	MyMath::Vector3 modelScale_ = { 1.0f, 1.0f, 1.0f };
	std::array<EwanEngine::WorldTransform, kGhostCount> ghostTransforms_;
	std::array<EwanEngine::ObjectColor, kGhostCount> ghostColors_;
	/// <summary>残像の濃さ（0〜1）。突進中は 1 に向かい、終わると 0 へ薄れる</summary>
	float ghostStrength_ = 0.0f;
	/// <summary>まだ残像に使える履歴が溜まっていない数（突進を始めた直後は手前の位置に重なるので出さない）</summary>
	int historyCount_ = 0;

	// --- 前の光の盾 ---
	EwanEngine::WorldTransform shieldTransform_;
	EwanEngine::WorldTransform shieldCoreTransform_;
	EwanEngine::ObjectColor shieldColor_;
	EwanEngine::ObjectColor shieldCoreColor_;
	float shieldStrength_ = 0.0f;

	// --- 流れる線 ---
	std::array<Line, kLineCount> lines_;
	EwanEngine::ObjectColor lineColor_;
	int lineSpawnTimer_ = 0;

	// --- 出だしの光 ---
	EwanEngine::WorldTransform burstTransform_;
	EwanEngine::ObjectColor burstColor_;
	MyMath::Vector3 burstPosition_ = { 0.0f, 0.0f, 0.0f };
	int burstTimer_ = 0;

	int age_ = 0;
	std::mt19937 random_{ 12345u };

	// --- 調整値 ---
	MyMath::Vector4 ghostColorValue_ = { 0.25f, 0.55f, 1.0f, 0.55f };
	MyMath::Vector4 shieldColorValue_ = { 0.3f, 0.75f, 1.0f, 0.45f };
	MyMath::Vector4 shieldCoreColorValue_ = { 0.85f, 0.95f, 1.0f, 0.6f };
	MyMath::Vector4 lineColorValue_ = { 0.6f, 0.85f, 1.0f, 0.7f };
	MyMath::Vector4 burstColorValue_ = { 0.5f, 0.8f, 1.0f, 0.8f };
	/// <summary>盾の大きさ（車の当たりの半分の高さに対する倍率）と、車の前端からの出っ張り</summary>
	float shieldHeightScale_ = 1.5f;
	float shieldForward_ = 0.2f;
	/// <summary>流れる線を出す間隔（フレーム）と、線の寿命（フレーム）</summary>
	int lineSpawnInterval_ = 1;
	int lineLifeFrames_ = 12;
	/// <summary>出だしの光の長さ（フレーム）と、最大の大きさ</summary>
	int burstFrames_ = 12;
	float burstMaxScale_ = 2.5f;
	/// <summary>突進が終わってから薄れきるまでのフレーム数</summary>
	int fadeOutFrames_ = 10;
};
