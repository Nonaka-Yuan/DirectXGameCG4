#include "ThrustLimitGame.h"
#include "GlobalVariables.h"
#include "Game/Action/ActionTable.h"
#include "Game/AI/AIBehaviorTable.h"
#include "Game/Character/MachineSpec.h"
#include "Game/Effect/ThrusterTable.h"
#include "Game/Scene/BattleScene.h"
#include "Game/Scene/CockpitTransition.h"
#include "Game/Scene/GameContext.h"
#include "Game/Scene/TitleScene.h"
#include "Game/Sound/SoundPlayer.h"

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;

ThrustLimitGame::ThrustLimitGame() = default;
ThrustLimitGame::~ThrustLimitGame() = default;

void ThrustLimitGame::Initialize() {
	GlobalVariables::GetInstance()->LoadFiles();

	// 音の表を読んで、SEを先に読み込む。**鳴らす瞬間に読むと、その場で引っかかります**。
	// 無いファイルはその id が鳴らないだけなので、音源が揃う前でも起動できます
	SoundPlayer::GetInstance()->Initialize();

	context_ = std::make_unique<GameContext>();
	GameContext& context = *context_;

	// **戦場はここで1度だけ組み立てます。** やり直しのたびに作り直すと、
	// 毎回 .glb の読み込みとGPU確保が走ります
	context.world.Initialize();

	SceneLayout::Load(context.layout, GameContext::kLayoutPath);

	// **戦場の後に。** ライトは BattleWorld::Initialize が全モデル共通の既定として
	// 設定するので、先に読むと真っ暗な機体になります
	context.titleStage.Initialize(context.layout.titleStage);

	context.ui.Initialize();

	// タイトルから戦闘へは、暗転してから扉が開く
	auto cockpit = [&context] { return std::make_unique<CockpitTransition>(context, true); };

	scenes_.Register("Title", [&context] { return std::make_unique<TitleScene>(context); });
	scenes_.Register("Battle",
		[&context] { return std::make_unique<BattleScene>(context, BattleWorld::Mode::Battle); }, cockpit);
	scenes_.Register("Practice",
		[&context] { return std::make_unique<BattleScene>(context, BattleWorld::Mode::Practice); }, cockpit);

	// タイトルは通さず、起動直後からプラクティスへ。
	// タイトル／ウェーブ／リザルトのコードはそのまま残す（削らない）。
	// 「Scenes」パネルの Jump や、ポーズ→タイトルからは今までどおり辿れる
	scenes_.Start("Practice");
}

void ThrustLimitGame::Finalize() {
	scenes_.Clear();
	context_.reset();

	// 音のバッファを返す。エンジン（XAudio2）はこの後も生きています
	SoundPlayer::GetInstance()->Finalize();

	// 機体名で引く表。**残すと、作り直した後に消えた表を指したままになります**
	MachineTable::Finalize();
	ActionTable::Finalize();
	AIBehaviorTable::Finalize();
	ThrusterTable::Finalize();
}

void ThrustLimitGame::Update() {
	// BGMのフェードと、同じSEの鳴らしすぎの抑え。画面に関係なく回します
	SoundPlayer::GetInstance()->Update();

	scenes_.Update();
}

void ThrustLimitGame::Draw() {
	scenes_.Draw();
}

void ThrustLimitGame::DrawImGui() {
#ifdef _DEBUG
	GameContext& context = *context_;

	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::Begin("Scene");
	ImGui::Text("Cursor: %d / %d", context.ui.menu.GetCursor(), context.ui.menu.GetItemCount());

	// 音は画面をまたいで鳴るので、戦場のパネルではなくここに出します。
	// **今の曲は畳んでも見えます**（音源が揃うまでは、鳴っている証拠がこれだけです）
	SoundPlayer::GetInstance()->DrawImGui();

	// 絵を書き出し直した後に、ゲームを終わらせずに読み直せるようにしておく
	ImGui::SeparatorText("Title Stage");
	if (ImGui::Button("Reload Title Stage")) { context.titleStage.Reload(context.layout.titleStage); }
	ImGui::SameLine();
	if (context.titleStage.IsReady()) {
		ImGui::TextDisabled("%s", context.titleStage.GetLoadedPath().c_str());
	} else {
		ImGui::TextDisabled("not loaded (resources/%s/%s.glb)",
			context.layout.titleStage.model.c_str(), context.layout.titleStage.model.c_str());
	}

	if (ImGui::CollapsingHeader("Scene Layout")) {
		if (ImGui::Button("Save Layout")) { SceneLayout::Save(context.layout, GameContext::kLayoutPath); }
		ImGui::SameLine();
		if (ImGui::Button("Reload Layout")) { SceneLayout::Load(context.layout, GameContext::kLayoutPath); }
		ImGui::SameLine();
		if (ImGui::Button("Reset Layout")) { context.layout = SceneLayout{}; }
		ImGui::TextDisabled("%s", GameContext::kLayoutPath);

		context.layout.DrawImGui();
	}
	ImGui::End();
#endif

	// 積んでいるシーンと Jump は「Scenes」パネル
	scenes_.DrawImGui();

	// 戦場のデバッグ表示は今までどおり
	context_->world.DrawImGui();
}
