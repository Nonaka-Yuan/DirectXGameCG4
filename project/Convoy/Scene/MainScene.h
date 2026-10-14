#pragma once
#include "EwanEngine.h"
#include <memory>
#include "../Enemy/EnemyManager.h"
#include "../FollowCamera.h"
#include "../Player.h"
#include "../Stage.h"
#include "../StageEditor.h"

/// <summary>
/// ゲーム本編のシーン。ステージ・プレイヤー・追従カメラを持つ。Debug では F1 でステージエディタに切り替わる。
/// </summary>
class MainScene : public EwanEngine::IScene {
public:
	void Initialize() override;
	void Finalize() override;
	void Update() override;
	void Draw() override;
	void DrawImGui() override;

	const char* GetDebugName() const override { return "Main"; }

private:
	EwanEngine::Camera camera_;

	/// <summary>
	/// 平行光源。**3Dモデルを描くシーンには必ず1つ要ります。**
	/// </summary>
	/// <remarks>
	/// `Model::SetDefaultDirectionalLight` に渡しておかないと、モデルのシェーダが使う定数が空のまま描かれ、
	/// Debug では D3D12 のエラーで止まります。シーンを出るときに外します（消えた後に指したままにしない）。
	/// </remarks>
	std::unique_ptr<EwanEngine::DirectionalLight> directionalLight_;

	/// <summary>空。エンジンの既定の空を使います（`DefaultEnvironmentMapPath()`）</summary>
	std::unique_ptr<EwanEngine::Skybox> skybox_;

	/// <summary>プレイヤーを開始位置に戻し、敵を置き場所から出し直す。snapCamera が false ならカメラは補間で戻る</summary>
	void RestartStage(bool snapCamera);

	Stage stage_;
	Player player_;
	EnemyManager enemies_;
	FollowCamera followCamera_;

#ifdef _DEBUG
	/// <summary>F1 で切り替える。編集中はプレイヤーを止めて、カメラはエディタが動かす</summary>
	StageEditor editor_;
	bool isEditing_ = false;
#endif
};
