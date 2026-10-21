#include "MainScene.h"
#include <algorithm>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>起動時に読むステージ。エディタの保存先の初期値と同じ</summary>
	constexpr const char* kStagePath = "resources/stages/stage01.json";

	// --- HUD（描画先のピクセル。1920x1080 を基準に置く） ---
	/// <summary>プレイヤーの体力の目盛り1つの大きさと間隔</summary>
	constexpr Vector2 kHpPipSize = { 36.0f, 36.0f };
	constexpr float kHpPipGap = 10.0f;
	constexpr Vector2 kHpPipOrigin = { 40.0f, 40.0f };
	constexpr Vector4 kHpPipColor = { 0.3f, 0.85f, 1.0f, 1.0f };
	constexpr Vector4 kHpPipEmptyColor = { 0.0f, 0.0f, 0.0f, 0.5f };
	/// <summary>ボスの体力ゲージ（画面上の中央）</summary>
	constexpr Vector2 kBossGaugeSize = { 800.0f, 28.0f };
	constexpr float kBossGaugeTop = 40.0f;
	constexpr Vector4 kBossGaugeColor = { 1.0f, 0.3f, 0.25f, 1.0f };
}

void MainScene::Initialize() {
	camera_.Initialize();
	camera_.translation_ = { 0.0f, 1.0f, -30.0f };
	camera_.UpdateMatrix();
	camera_.TransferMatrix();
	
	directionalLight_ = std::make_unique<DirectionalLight>();
	directionalLight_->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
	directionalLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f };
	directionalLight_->data->direction = { 0.3f, -1.0f, 0.5f };
	directionalLight_->data->intensity = 1.0f;
	Model::SetDefaultDirectionalLight(directionalLight_.get());

	skybox_ = std::make_unique<Skybox>();
	skybox_->Initialize(DefaultEnvironmentMapPath());

	// ステージのファイルが無ければ、空のステージ（一番下の段だけ床）で始まる
	stage_.Initialize();
	player_.Initialize();
	enemies_.Initialize();
#ifdef _DEBUG
	editor_.SetEnemyTypes(enemies_.GetTypeNames());
#endif
	ChangeStage(kStagePath);
	phase_ = Phase::kPlaying;
}

void MainScene::ChangeStage(const std::string& path) {
	if (!stage_.Load(path)) {
		OutputDebugStringA(("[MainScene] failed to load stage " + path + "\n").c_str());
	}
	currentStagePath_ = path;
#ifdef _DEBUG
	editor_.SetFilePath(path);
#endif
	RestartStage(true);
}

void MainScene::BeginStageTransition(const std::string& path) {
	pendingStage_ = path;
	phase_ = Phase::kFadeOut;
	phaseTimer_ = 0;
}

void MainScene::RestartStage(bool snapCamera) {
	player_.Respawn(stage_.GetPlayerStart());
	if (snapCamera) {
		followCamera_.Snap(camera_, player_, stage_);
	} else {
		followCamera_.Reset(player_);
	}
	// 敵はカメラが映している範囲を見て出るので、カメラを合わせてから出し直す
	enemies_.Reset(stage_);
}

void MainScene::Finalize() {
	// ライトの実体はこのシーンと一緒に消えるので、既定から外しておく
	Model::SetDefaultDirectionalLight(nullptr);
	SetGameViewCursorVisible(false);
}

void MainScene::Update() {
#ifdef _DEBUG
	if (Input::GetInstance()->TriggerKey(DIK_F1)) {
		isEditing_ = !isEditing_;
		// 編集中はカーソルで指すので、ゲームの絵の上でもカーソルを消さない
		SetGameViewCursorVisible(isEditing_);
		if (!isEditing_) {
			// 編集を終えたら開始位置からやり直す。カメラは今の場所から補間で戻る
			RestartStage(false);
		}
	}
	if (isEditing_) {
		editor_.Update(camera_);
		return;
	}
#endif

	switch (phase_) {
	case Phase::kPlaying:
		UpdatePlaying();
		break;

	case Phase::kFadeOut:
		// 暗くなりきったら移る
		if (++phaseTimer_ >= fadeFrames_) {
			ChangeStage(pendingStage_);
			phase_ = Phase::kFadeIn;
			phaseTimer_ = 0;
		}
		break;

	case Phase::kFadeIn:
		if (++phaseTimer_ >= fadeFrames_) {
			phase_ = Phase::kPlaying;
			phaseTimer_ = 0;
		}
		break;

	case Phase::kCleared:
		// 倒したあとも少しのあいだは動ける。待ち終わったら最初のステージへ（クリア画面ができるまでの仮）
		UpdatePlaying();
		if (phase_ == Phase::kCleared && ++phaseTimer_ >= clearWaitFrames_) {
			BeginStageTransition(kStagePath);
		}
		break;
	}
}

void MainScene::UpdatePlaying() {
	player_.Update(stage_);
	enemies_.Update(stage_, player_, camera_);

	// やられたら今のステージの開始位置から。ミスの演出・残機ができたら置き換える
	if (player_.IsDefeated()) {
		if (phase_ == Phase::kCleared) {
			// ボスを倒したあとなら、やり直さずに（ボスを出し直さずに）最初のステージへ
			BeginStageTransition(kStagePath);
		} else {
			RestartStage(true);
		}
		return;
	}

	followCamera_.Update(camera_, player_, stage_);

	if (phase_ == Phase::kPlaying) {
		// ボスを倒した
		if (enemies_.IsBossDefeated()) {
			phase_ = Phase::kCleared;
			phaseTimer_ = 0;
			return;
		}
		// 右端に着いたら次のステージへ
		if (!stage_.GetNextStage().empty() && stage_.IsAtRightEnd(player_.GetCenter(), player_.GetHalfSize())) {
			BeginStageTransition(stage_.GetNextStage());
		}
	}
}

void MainScene::QueueHud() {
	ShapeDrawer* shapes = ShapeDrawer::GetInstance();

	// --- プレイヤーの体力。目盛りを横に並べる ---
	for (int i = 0; i < player_.GetMaxHp(); ++i) {
		const Vector2 leftTop = { kHpPipOrigin.x + i * (kHpPipSize.x + kHpPipGap), kHpPipOrigin.y };
		shapes->DrawQuad(Quad::FromRect(leftTop, kHpPipSize), i < player_.GetHp() ? kHpPipColor : kHpPipEmptyColor);
	}

	const float screenWidth = static_cast<float>(DirectXCommon::GetInstance()->GetWidth());
	const float screenHeight = static_cast<float>(DirectXCommon::GetInstance()->GetHeight());

	// --- ボスの体力。出ているあいだだけ ---
	float bossRate = 0.0f;
	if (enemies_.GetBossHpRate(bossRate)) {
		const Vector2 leftTop = { (screenWidth - kBossGaugeSize.x) * 0.5f, kBossGaugeTop };
		shapes->DrawGauge(Quad::FromRect(leftTop, kBossGaugeSize), bossRate, kBossGaugeColor);
	}

	// --- 暗転の幕 ---
	float fade = 0.0f;
	if (phase_ == Phase::kFadeOut) {
		fade = static_cast<float>(phaseTimer_) / static_cast<float>(fadeFrames_);
	} else if (phase_ == Phase::kFadeIn) {
		fade = 1.0f - static_cast<float>(phaseTimer_) / static_cast<float>(fadeFrames_);
	}
	fade = std::clamp(fade, 0.0f, 1.0f);
	if (fade > 0.0f) {
		shapes->DrawQuad(Quad::FromRect({ 0.0f, 0.0f }, { screenWidth, screenHeight }), { 0.0f, 0.0f, 0.0f, fade });
	}
}

void MainScene::Draw() {
	skybox_->Draw(camera_);

	stage_.Draw(camera_);
	enemies_.Draw(camera_);
	player_.Draw(camera_);

	// HUD。積み荷はこのフレームの分だけにする（描画1回につき1回積む）
	ShapeDrawer* shapes = ShapeDrawer::GetInstance();
	shapes->Reset();
#ifdef _DEBUG
	const bool showsHud = !isEditing_;
#else
	const bool showsHud = true;
#endif
	if (showsHud) {
		QueueHud();
	}
	Sprite::PreDraw();
	shapes->ExecuteDraw();
	Sprite::PostDraw();
}

void MainScene::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Convoy");
	ImGui::TextUnformatted(isEditing_ ? "F1: back to game" : "F1: stage editor");
	ImGui::Text("stage = %s", currentStagePath_.c_str());
	if (ImGui::Button("Restart from first stage")) {
		BeginStageTransition(kStagePath);
	}
	ImGui::DragFloat3("Light dir", &directionalLight_->data->direction.x, 0.01f, -1.0f, 1.0f);
	ImGui::End();
	if (isEditing_) {
		editor_.DrawImGui(stage_, camera_);
	} else {
		player_.DrawImGui();
		followCamera_.DrawImGui();
		enemies_.DrawImGui();
	}
#endif
}
