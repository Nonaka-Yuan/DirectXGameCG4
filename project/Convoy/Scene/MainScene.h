#pragma once
#include "EwanEngine.h"
#include <memory>

/// <summary>
/// 最初のシーン。空・平行光源・カメラ・回る球だけ。ここから作り始めてください。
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

	std::unique_ptr<EwanEngine::Model> sphere_;
	EwanEngine::WorldTransform sphereTransform_;

	/// <summary>1フレームあたりの回転（ラジアン）。60Hz固定なので、フレーム数で考えて大丈夫です</summary>
	float spinPerFrame_ = 0.02f;
};
