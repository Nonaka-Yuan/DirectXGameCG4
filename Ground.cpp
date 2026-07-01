#include "Ground.h"

using namespace EwanEngine;
using namespace MyMath;


Ground::Ground() {
}

Ground::~Ground() {
}

void Ground::Initialize() {
	model_ = Model::CreateFromOBJ("ground");
	worldTransform_.Initialize();
}

void Ground::Update() {
	worldTransform_.UpdateMatrix();
	worldTransform_.TransferMatrix();
}

void Ground::Draw(const EwanEngine::Camera& camera) {
	model_->Draw(worldTransform_, camera);
}
