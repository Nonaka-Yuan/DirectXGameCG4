#pragma once
#include "EwanEngine/EwanEngine.h"

class SkyDome {
public:
	SkyDome();
	~SkyDome();
	void Initialize(EwanEngine::Model* model);
	void Update();
	void Draw(const EwanEngine::Camera& camera);

private:
	// ワールド変換データ
	EwanEngine::WorldTransform worldTransform_;
	// モデル
	EwanEngine::Model* model_ = nullptr;
};