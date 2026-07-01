#include "SkyDome.h"

using namespace EwanEngine;
using namespace MyMath;


SkyDome::SkyDome() {
}

SkyDome::~SkyDome() {
}

void SkyDome::Initialize(EwanEngine::Model* model) {
	worldTransform_.Initialize();
	model_ = model;
}

void SkyDome::Update() {
	worldTransform_.UpdateMatrix();
	worldTransform_.TransferMatrix();
}

void SkyDome::Draw(const EwanEngine::Camera& camera) {
	model_->Draw(worldTransform_, camera);
}