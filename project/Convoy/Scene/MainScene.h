#pragma once
#include "EwanEngine.h"
#include <memory>
#include <string>
#include "../Enemy/EnemyManager.h"
#include "../FollowCamera.h"
#include "../Player.h"
#include "../Stage.h"
#include "../StageEditor.h"

/// <summary>
/// ゲーム本編のシーン。ステージ・プレイヤー・敵・追従カメラを持つ。Debug では F1 でステージエディタに切り替わる。
/// </summary>
/// <remarks>
/// ステージに次のステージ（next）があれば、右端に着いたところで暗転して移る（ボス部屋への移動）。
/// やられたら今いるステージの開始位置から。ボスを倒したら少し待って最初のステージへ戻る（クリア画面ができるまでの仮）。
/// </remarks>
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

	/// <summary>今の場面。暗転のあいだはゲームを止める</summary>
	enum class Phase {
		kPlaying,
		/// <summary>暗くしていく。暗くなりきったら pendingStage_ に移る</summary>
		kFadeOut,
		/// <summary>明るくしていく</summary>
		kFadeIn,
		/// <summary>ボスを倒した。少し待ってから最初のステージへ</summary>
		kCleared,
	};

	/// <summary>プレイヤーを開始位置に戻し、敵を置き場所から出し直す。snapCamera が false ならカメラは補間で戻る</summary>
	void RestartStage(bool snapCamera);

	/// <summary>path のステージを読んで、その開始位置から始める</summary>
	void ChangeStage(const std::string& path);

	/// <summary>暗転して path のステージへ移る</summary>
	void BeginStageTransition(const std::string& path);

	/// <summary>ゲームが動いているときの1フレーム</summary>
	void UpdatePlaying();

	/// <summary>体力ゲージと暗転の幕を ShapeDrawer に積む</summary>
	void QueueHud();

	Stage stage_;
	Player player_;
	EnemyManager enemies_;
	FollowCamera followCamera_;

	/// <summary>今いるステージのファイル</summary>
	std::string currentStagePath_;

	Phase phase_ = Phase::kPlaying;
	int phaseTimer_ = 0;
	/// <summary>暗転が終わったら移るステージ</summary>
	std::string pendingStage_;
	/// <summary>暗くする・明るくする長さ（フレーム）</summary>
	int fadeFrames_ = 30;
	/// <summary>ボスを倒してから最初のステージへ戻るまで</summary>
	int clearWaitFrames_ = 180;

#ifdef _DEBUG
	/// <summary>F1 で切り替える。編集中はプレイヤーを止めて、カメラはエディタが動かす</summary>
	StageEditor editor_;
	bool isEditing_ = false;
#endif
};
