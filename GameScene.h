#pragma once
#include "EwanEngine.h"
#include "Ground.h"
#include "Game/Camera/FollowCamera.h"
#include "Game/Character/Character.h"
#include "Game/Character/PlayerController.h"
#include <memory>
#include <sstream>

// 前方宣言
class SkyDome;

class GameScene {
public:
	GameScene();
	~GameScene();

	void Initialize();
	void Update();
	void Draw();

private:
	// --- カメラ ---
	EwanEngine::Camera camera_;
	FollowCamera followCamera_;

	// --- デバッグカメラ ---
	bool isDebugCameraActive_ = false;
	EwanEngine::DebugCamera debugCamera_;

	// --- ライト ---
	std::unique_ptr<EwanEngine::DirectionalLight> directionalLight_;
	std::unique_ptr<EwanEngine::PointLight> pointLight_;
	std::unique_ptr<EwanEngine::SpotLight> spotLight_;

	// --- 自機 ---
	// Character は自機・敵機の共通クラス。人間が動かすかCPUが動かすかは
	// 差し込む IController だけで決まる（M4でここに AIController の敵が並ぶ）
	std::unique_ptr<Character> player_;
	PlayerController playerController_;
	std::unique_ptr<EwanEngine::Model> playerModel_; // プレイヤー用のモデル
	uint32_t uvCheckerHandle_ = 0;

	// スカイドーム
	std::unique_ptr<SkyDome> skyDome_;
	std::unique_ptr<EwanEngine::Model> skyDomeModel_; // スカイドーム用のモデル

	std::unique_ptr<EwanEngine::Skybox> skybox_;

	// グラウンド
	std::unique_ptr<Ground> ground_;
	std::unique_ptr<EwanEngine::Model> groundModel_;

	// キーボード入力
	EwanEngine::Input* input_ = nullptr;
};
