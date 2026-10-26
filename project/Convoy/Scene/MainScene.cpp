#include "MainScene.h"
#include "ResultScene.h"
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
	/// <summary>レベル表示（画面右上）。数字の高さ・右上の余白・「LV」の文字</summary>
	constexpr float kLevelDigitHeight = 64.0f;
	constexpr Vector2 kLevelMargin = { 40.0f, 32.0f };
	/// <summary>「LV」の字の高さ（数字に対する比）・線の太さ（字の高さに対する比）・字の幅（同）</summary>
	constexpr float kLevelLabelScale = 0.6f;
	constexpr float kLevelLabelStroke = 0.18f;
	constexpr float kLevelLabelWidth = 0.6f;
	/// <summary>「LV」と数字の間・L と V の間（字の高さに対する比）</summary>
	constexpr float kLevelLabelGap = 0.35f;
	constexpr Vector4 kLevelColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	/// <summary>レベルが上がった瞬間の色と、大きくなる割合</summary>
	constexpr Vector4 kLevelUpColor = { 1.0f, 0.9f, 0.2f, 1.0f };
	constexpr float kLevelUpPop = 0.3f;

	constexpr const char* kLevelPath = "resources/player/level.json";
	constexpr const char* kNumbersPath = "resources/hud/numbers.png";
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

	// ステージのファイルが無ければ、空のステージ（一番下の段だけ床）で始まる
	stage_.Initialize();
	player_.Initialize();
	enemies_.Initialize();
	level_.Load(kLevelPath);
	levelNumber_.Initialize(kNumbersPath);
	whiteTexture_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
	fadeSprite_ = Sprite::Create(whiteTexture_, { 0.0f, 0.0f });
	// Sprite の基準点は既定で中心。左上 (0, 0) から画面全体を覆うように
	fadeSprite_->SetAnchorPoint({ 0.0f, 0.0f });
#ifdef _DEBUG
	editor_.SetEnemyTypes(enemies_.GetTypeNames());
#endif
	ChangeStage(start_.stagePath.empty() ? kStagePath : start_.stagePath);
	// リトライではレベルを持ち越す（ChangeStage が最初のステージで1に戻した後に入れる）
	if (start_.level > 1) {
		level_.SetLevel(start_.level);
	}
	playFrames_ = start_.playFrames;
	phase_ = Phase::kPlaying;
}

void MainScene::ChangeStage(const std::string& path) {
	if (!stage_.Load(path)) {
		OutputDebugStringA(("[MainScene] failed to load stage " + path + "\n").c_str());
	}
	currentStagePath_ = path;
	if (!skybox_ || skyboxPath_ != stage_.GetSkyboxPath()) {
		skyboxPath_ = stage_.GetSkyboxPath();
		skybox_ = std::make_unique<Skybox>();
		skybox_->Initialize(skyboxPath_);
	}
	// 最初のステージから始めるとき（起動・クリア後・やり直し）はレベルも1から
	if (path == kStagePath) {
		level_.Reset();
	}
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
	// 最初のフレームから姿勢（スキニング）を作っておく。作る前に描くと形が崩れる
	player_.UpdateAnimation(camera_);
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
		// 倒したあとも少しのあいだは動ける。待ち終わったらクリアの結果
		UpdatePlaying();
		if (phase_ == Phase::kCleared && ++phaseTimer_ >= clearWaitFrames_) {
			ShowResult(true);
		}
		break;

	case Phase::kDefeated:
		// やられた瞬間で止めて見せてから、ゲームオーバーの結果
		if (++phaseTimer_ >= defeatWaitFrames_) {
			ShowResult(false);
		}
		break;

	case Phase::kResult:
		break;
	}
}

void MainScene::ShowResult(bool isClear) {
	ResultScene::Info info;
	info.kind = isClear ? ResultScene::Kind::kClear : ResultScene::Kind::kGameOver;
	info.level = level_.GetLevel();
	info.playFrames = playFrames_;
	info.retryStage = currentStagePath_;
	// やられたらレベル1に戻す設定（level.json の resetOnDeath）なら、リトライも1から
	info.retryLevel = level_.ResetsOnDeath() ? 1 : level_.GetLevel();
	Scenes().Push(std::make_unique<ResultScene>(fonts_, info));
	phase_ = Phase::kResult;
	phaseTimer_ = 0;
}

void MainScene::UpdatePlaying() {
	++playFrames_;
	player_.Update(stage_);
	enemies_.Update(stage_, player_, level_, camera_);
	level_.Update();

	// やられたら少し止まってからゲームオーバー。ボスを倒したあとなら（落ちたなど）そのままクリア
	if (player_.IsDefeated()) {
		if (phase_ == Phase::kCleared) {
			ShowResult(true);
		} else {
			phase_ = Phase::kDefeated;
			phaseTimer_ = 0;
		}
		return;
	}

	followCamera_.Update(camera_, player_, stage_);
	player_.UpdateAnimation(camera_);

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

	// --- ボスの体力。出ているあいだだけ ---
	float bossRate = 0.0f;
	if (enemies_.GetBossHpRate(bossRate)) {
		const Vector2 leftTop = { (screenWidth - kBossGaugeSize.x) * 0.5f, kBossGaugeTop };
		shapes->DrawGauge(Quad::FromRect(leftTop, kBossGaugeSize), bossRate, kBossGaugeColor);
	}

	QueueLevel();
}

void MainScene::QueueLevel() {
	ShapeDrawer* shapes = ShapeDrawer::GetInstance();
	const float screenWidth = static_cast<float>(DirectXCommon::GetInstance()->GetWidth());

	// 上がった瞬間は黄色く光り、少し大きくなって戻る（下端を揃えたまま上に伸びる）
	const float flash = level_.GetLevelUpFlash();
	const float height = kLevelDigitHeight * (1.0f + kLevelUpPop * flash);
	const Vector4 color = {
		kLevelColor.x + (kLevelUpColor.x - kLevelColor.x) * flash,
		kLevelColor.y + (kLevelUpColor.y - kLevelColor.y) * flash,
		kLevelColor.z + (kLevelUpColor.z - kLevelColor.z) * flash,
		1.0f,
	};
	const float bottom = kLevelMargin.y + kLevelDigitHeight;

	// --- 数字（右揃え） ---
	const float numberLeft = levelNumber_.Set(level_.GetLevel(), { screenWidth - kLevelMargin.x, bottom - height }, height, color);

	// --- 「LV」。数字の素材に文字が無いので四角で組む。数字の左に、下端を揃えて置く ---
	const float labelHeight = height * kLevelLabelScale;
	const float stroke = labelHeight * kLevelLabelStroke;
	const float labelWidth = labelHeight * kLevelLabelWidth;
	const float gap = labelHeight * kLevelLabelGap;
	const float top = bottom - labelHeight;

	// V：上の両端から下の真ん中へ、2本の斜めの線
	const float vRight = numberLeft - gap;
	const float vLeft = vRight - labelWidth;
	const float vCenter = (vLeft + vRight) * 0.5f;
	shapes->DrawQuad({ { vLeft, top }, { vLeft + stroke, top }, { vCenter + stroke * 0.5f, bottom }, { vCenter - stroke * 0.5f, bottom } }, color);
	shapes->DrawQuad({ { vRight - stroke, top }, { vRight, top }, { vCenter + stroke * 0.5f, bottom }, { vCenter - stroke * 0.5f, bottom } }, color);

	// L：縦の線と、下の横の線
	const float lLeft = vLeft - gap * 0.5f - labelWidth * 0.8f;
	shapes->DrawQuad(Quad::FromRect({ lLeft, top }, { stroke, labelHeight }), color);
	shapes->DrawQuad(Quad::FromRect({ lLeft, bottom - stroke }, { labelWidth * 0.8f, stroke }), color);
}

float MainScene::GetFadeAlpha() const {
	float fade = 0.0f;
	if (phase_ == Phase::kFadeOut) {
		fade = static_cast<float>(phaseTimer_) / static_cast<float>(fadeFrames_);
	} else if (phase_ == Phase::kFadeIn) {
		fade = 1.0f - static_cast<float>(phaseTimer_) / static_cast<float>(fadeFrames_);
	}
	return std::clamp(fade, 0.0f, 1.0f);
}

void MainScene::Draw() {
	skybox_->Draw(camera_);

	stage_.Draw(camera_);
	enemies_.Draw(camera_);
	player_.Draw(camera_);
	// 敵の弾は加算合成の光なので、不透明なものを全部描いたあと
	enemies_.DrawEffects(camera_);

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
	} else {
		levelNumber_.Hide();
	}

	// 暗転の幕は一番手前（HUD も覆う）
	const float fade = GetFadeAlpha();
	if (fade > 0.0f) {
		fadeSprite_->SetPosition({ 0.0f, 0.0f });
		fadeSprite_->SetSize({ static_cast<float>(DirectXCommon::GetInstance()->GetWidth()), static_cast<float>(DirectXCommon::GetInstance()->GetHeight()) });
		fadeSprite_->SetColor({ 0.0f, 0.0f, 0.0f, fade });
		fadeSprite_->Update();
	}

	Sprite::PreDraw();
	shapes->ExecuteDraw();
	levelNumber_.Draw();
	if (fade > 0.0f) {
		fadeSprite_->Draw(whiteTexture_);
	}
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
		level_.DrawImGui();
	}
#endif
}
