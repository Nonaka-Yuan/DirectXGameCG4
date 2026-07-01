#pragma once
#include "EwanEngine/EwanEngine.h"

class Ground {
public:
	Ground();
	~Ground();
	void Initialize();
	void Update();
	void Draw(const EwanEngine::Camera& camera);

private:
	// ワールド変換データ
	EwanEngine::WorldTransform worldTransform_;
	// モデル
	std::unique_ptr<EwanEngine::Model> model_ = nullptr;
};

