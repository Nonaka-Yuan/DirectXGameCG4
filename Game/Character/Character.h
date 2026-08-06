#pragma once
#include "EwanEngine.h"
#include "IController.h"
#include "Locomotion.h"
#include <memory>
#include <string>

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
	/// <summary>
	/// 機体を生成します。モデルは1体につき1インスタンスを所有します。
	/// </summary>
	/// <remarks>
	/// Model はアニメーション再生時刻とスケルトンを内部に持つため、
	/// 複数体で共有すると全員が同じポーズで動いてしまいます。
	/// glTFのパース結果は Model 側でキャッシュされるので、生成コストはテクスチャと
	/// 頂点バッファの確保だけです。
	/// </remarks>
	void Initialize(const std::string& modelName, IController* controller, const MyMath::Vector3& position);

	void Update(const EwanEngine::Camera& camera);
	void Draw(const EwanEngine::Camera& camera);

	/// <summary>ImGuiにこの機体のデバッグ情報を出します。</summary>
	void DrawImGui(const char* label);

	MyMath::Vector3 GetWorldPosition() const;

	/// <summary>ロックオンマーカーなどが狙う、機体の中心あたりの座標。</summary>
	MyMath::Vector3 GetCenterPosition() const;

	Locomotion& GetLocomotion() { return locomotion_; }
	const Locomotion& GetLocomotion() const { return locomotion_; }

	/// <summary>マテリアル設定などのためにモデルを取り出します。</summary>
	EwanEngine::Model* GetModel() { return model_.get(); }

	/// <summary>移動入力の基準となる向きを設定します（ロック時は対象への向き）。</summary>
	void SetMoveBasisYaw(float yaw) { locomotion_.SetMoveBasisYaw(yaw); }

private:
	IController* controller_ = nullptr;
	Locomotion locomotion_;

	std::unique_ptr<EwanEngine::Model> model_;
	EwanEngine::WorldTransform worldTransform_;

	/// <summary>
	/// モデルの正面と yaw=0 のズレを吸収するオフセット。
	/// 現在のモデルは +Z を正面としているため0です。
	/// </summary>
	static constexpr float kModelYawOffset = 0.0f;

	/// <summary>機体中心の高さ（ロックオンマーカーの表示位置）</summary>
	static constexpr float kCenterHeight = 5.0f;
};
