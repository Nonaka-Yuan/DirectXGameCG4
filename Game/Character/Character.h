#pragma once
#include "EwanEngine.h"
#include "IController.h"
#include "Locomotion.h"

/// <summary>
/// 戦闘に参加する機体（自機・敵機の共通クラス）。
/// </summary>
/// <remarks>
/// 自機と敵機の違いは「差し込まれた IController が人間かCPUか」だけです。
/// 敵専用の移動処理を書き足したくなったら、それは AIController 側に持たせる合図です。
///
/// M2以降ここに ActionSystem（技の発生・硬直・キャンセル）と
/// Status（HP・ダウン値・覚醒ゲージ）が乗ります。
/// </remarks>
class Character {
public:
	void Initialize(EwanEngine::Model* model, IController* controller, const MyMath::Vector3& position);

	void Update(const EwanEngine::Camera& camera);
	void Draw(const EwanEngine::Camera& camera);

	/// <summary>ImGuiにこの機体のデバッグ情報を出します。</summary>
	void DrawImGui(const char* label);

	MyMath::Vector3 GetWorldPosition() const;

	Locomotion& GetLocomotion() { return locomotion_; }
	const Locomotion& GetLocomotion() const { return locomotion_; }

	/// <summary>移動入力の基準となる向きを設定します（M0はカメラyaw）。</summary>
	void SetMoveBasisYaw(float yaw) { locomotion_.SetMoveBasisYaw(yaw); }

private:
	IController* controller_ = nullptr;
	Locomotion locomotion_;

	EwanEngine::Model* model_ = nullptr;
	EwanEngine::WorldTransform worldTransform_;

	/// <summary>
	/// モデルの正面と yaw=0 のズレを吸収するオフセット。
	/// 現在のモデルは +Z を正面としているため0です。
	/// </summary>
	static constexpr float kModelYawOffset = 0.0f;
};
