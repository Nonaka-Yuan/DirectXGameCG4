#include "SceneManager.h"
#include "Game/Sound/SoundPlayer.h"

#include <algorithm>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>タイトルの項目</summary>
	enum TitleItem {
		kTitleStart = 0,
		kTitlePractice,
		kTitleQuit,
		kTitleItemCount,
	};

	/// <summary>結果の項目</summary>
	enum ResultItem {
		kResultRetry = 0,
		kResultToTitle,
		kResultItemCount,
	};

	/// <summary>ポーズの項目</summary>
	enum PauseItem {
		kPauseResume = 0,
		kPauseToTitle,
		kPauseItemCount,
	};

	/// <summary>
	/// 開き具合（0で閉じ切り、1で全開）。
	/// </summary>
	/// <remarks>
	/// 減速しながら開いて、`overshoot` のぶんだけ一度行き過ぎてから戻ります
	/// （いわゆる easeOutBack）。**0を渡すと行き過ぎなしの素直な減速**になります。
	///
	/// フレームは60fps基準の整数のまま受け取ります。秒に落とすのは
	/// この中の割り算1回だけです。
	/// </remarks>
	float OpenRate(int frame, int frames, float overshoot) {
		if (frames <= 0) {
			return 1.0f; // 演出なし。出た瞬間から全開
		}
		if (frame <= 0) {
			return 0.0f;
		}
		if (frame >= frames) {
			return 1.0f;
		}

		const float t = static_cast<float>(frame) / static_cast<float>(frames);
		const float u = t - 1.0f;
		return 1.0f + (overshoot + 1.0f) * u * u * u + overshoot * u * u;
	}
}

void SceneManager::Initialize() {
	// **戦場はここで1度だけ組み立てます。** やり直しのたびに作り直すと、
	// 毎回 .glb の読み込みとGPU確保が走ります
	world_.Initialize();

	SceneLayout::Load(layout_, kLayoutPath);

	// **戦場の後に。** ライトは BattleWorld::Initialize が全モデル共通の既定として
	// 設定するので、先に読むと真っ暗な機体になります
	titleStage_.Initialize(layout_.titleStage);

	banner_.Initialize();
	prompt_.Initialize();
	decideGuide_.Initialize();
	veil_.Initialize();
	transitionVeil_.Initialize();
	for (SceneSprite& door : battleDoors_) {
		door.Initialize();
	}
	for (SceneSprite& item : menuItems_) {
		item.Initialize();
	}

	// タイトルは通さず、起動直後からプラクティスへ。
	// タイトル／ウェーブ／リザルトのコードはそのまま残す（削らない）。
	// Debugパネルの Jump ボタンや、ポーズ→タイトルからは今までどおり辿れる
	StartBattle(BattleWorld::Mode::Practice);
}

void SceneManager::ChangePhase(Phase next) {
	phase_ = next;
	phaseFrame_ = 0;

	// 画面ごとの「入ったときの決めごと」はここに集めます。
	// 各 Update に散らすと、入り直したときだけ通らない初期化が生まれます
	// BGMもここで決めます。**同じ曲を指し直しても切れません**（`PlayBgm` が見ています）。
	// タイトルの2画面をまたいでも曲が続くのはそのためです
	SoundPlayer* sound = SoundPlayer::GetInstance();

	switch (phase_) {
	case Phase::TitleAttract:
		drawsWorld_ = false;
		menuItemCount_ = 0;
		sound->SetBgmDuck(1.0f);
		sound->PlayBgm("bgm_title");
		break;

	case Phase::TitleMenu:
		drawsWorld_ = false;
		menu_.SetItemCount(kTitleItemCount);
		sound->PlayBgm("bgm_title");
		break;

	case Phase::TitleFadeOut:
		// タイトルを描いたまま暗くする。**戦場はまだ組み立てません**
		drawsWorld_ = false;
		// 戦闘の曲をここで読んでおく。**初回は展開に1秒ほどかかります。**
		// 扉が開く瞬間に読むと、いちばん見せたいところで固まります
		sound->Preload("bgm_battle");
		break;

	case Phase::Battle:
		drawsWorld_ = true;
		menuItemCount_ = 0;
		// **扉をこの場で閉じ切った状態にします。** 次のフレームまで待つと、
		// 戦場を1フレームだけ素通しで見せてしまいます（まだ誰も更新していない
		// カメラと姿勢で描かれるので、空だけが映ったように見えます）
		drawsBattleDoors_ = ApplyBattleDoors();
		// ポーズから戻ったときは、下げていた音量を戻すだけ。**曲は頭から鳴り直しません**
		sound->SetBgmDuck(1.0f);
		sound->PlayBgm("bgm_battle");
		break;

	case Phase::Paused:
		// 戦場は描くが動かさない。`Update` を呼ばないだけで止まります
		drawsWorld_ = true;
		menu_.SetItemCount(kPauseItemCount);
		// **止めずに下げます。** 止めると開閉のたびに曲が頭へ戻ります
		sound->SetBgmDuck(kPausedBgmScale);
		sound->Play("se_ui_pause_open");
		break;

	case Phase::ResultSettle:
		// **まだ止めません。** 爆発と飛んでいる弾を見せるための間です
		drawsWorld_ = true;
		menuItemCount_ = 0;
		// 暗転の起点。決着は必ずここを通るので、戻すのはここだけで足ります
		resultVeilFrame_ = 0;
		sound->Play("se_result_appear");
		sound->PlayBgm(
			(world_.GetResult() == BattleWorld::Result::Clear)
				? "bgm_result_clear"
				: "bgm_result_failed");
		break;

	case Phase::ResultMenu:
		drawsWorld_ = true;
		menu_.SetItemCount(kResultItemCount);
		break;
	}
}

void SceneManager::StartBattle(BattleWorld::Mode mode) {
	world_.Reset(mode, NextWaveSeed());
	// 「ミッション開始」。**決定音とは別**で、実際に戦闘が始まる瞬間に鳴らします
	SoundPlayer::GetInstance()->Play("se_ui_start");

	// 扉を閉じた状態から始める。**暗転の終わりが真っ黒なので、境目が見えません**
	doorFrame_ = 0;
	ChangePhase(Phase::Battle);
}

void SceneManager::BeginTitleFadeOut(BattleWorld::Mode mode) {
	pendingMode_ = mode;
	ChangePhase(Phase::TitleFadeOut);
}

bool SceneManager::IsPausePressed() {
	Input* input = Input::GetInstance();
	if (input->TriggerKey(DIK_ESCAPE)) {
		return true;
	}

	XINPUT_STATE current{};
	XINPUT_STATE previous{};
	if (!input->GetJoystickState(0, current) || !input->GetJoystickStatePrevious(0, previous)) {
		return false;
	}
	const bool now = (current.Gamepad.wButtons & XINPUT_GAMEPAD_START) != 0;
	const bool before = (previous.Gamepad.wButtons & XINPUT_GAMEPAD_START) != 0;
	return now && !before;
}

void SceneManager::Update() {
	++phaseFrame_;

	switch (phase_) {
	case Phase::TitleAttract: UpdateTitleAttract(); break;
	case Phase::TitleMenu:    UpdateTitleMenu();    break;
	case Phase::TitleFadeOut: UpdateTitleFadeOut(); break;
	case Phase::Battle:       UpdateBattle();       break;
	case Phase::Paused:       UpdatePaused();       break;
	case Phase::ResultSettle: UpdateResultSettle(); break;
	case Phase::ResultMenu:   UpdateResultMenu();   break;
	}
}

void SceneManager::UpdateTitleAttract() {
	titleStage_.Update(layout_.titleStage);
	banner_.Apply(layout_.titleLogo);
	prompt_.Apply(layout_.titlePrompt);

	// 入った最初のフレームは見送る。決定ボタンで戻ってきたとき、
	// その押下をそのまま拾って一瞬でメニューが開いてしまう
	// **メンバ経由で呼びます。** どちらのデバイスで押したかをここで覚えて、
	// 次の画面の決定ボタンの絵に使います
	if (phaseFrame_ > 1 && menu_.IsAnyButtonPressed()) {
		ChangePhase(Phase::TitleMenu);
	}
}

void SceneManager::UpdateTitleMenu() {
	titleStage_.Update(layout_.titleStage);
	banner_.Apply(layout_.titleLogo);
	ApplyMenu(layout_.titleMenuTextures, kTitleItemCount);

	const int decided = menu_.Update();
	if (decided < 0) {
		return;
	}

	// **すぐには始めません。** 暗転してから戦場を組み立てます
	switch (decided) {
	case kTitleStart:    BeginTitleFadeOut(BattleWorld::Mode::Battle);   break;
	case kTitlePractice: BeginTitleFadeOut(BattleWorld::Mode::Practice); break;
	case kTitleQuit:     wantsQuit_ = true;                              break;
	}
}

void SceneManager::UpdateTitleFadeOut() {
	// タイトルはそのまま描き続けます。**上から幕を濃くしていくだけ**
	titleStage_.Update(layout_.titleStage);
	banner_.Apply(layout_.titleLogo);
	ApplyMenu(layout_.titleMenuTextures, kTitleItemCount);

	const int frames = (std::max)(layout_.transitionFadeFrames, 1);
	const float rate = std::clamp(static_cast<float>(phaseFrame_) / static_cast<float>(frames), 0.0f, 1.0f);

	SceneRect rect = layout_.transitionVeil;
	rect.color.w = layout_.transitionVeil.color.w * rate;
	transitionVeil_.Apply(rect);

	// 曲も一緒に引く。**暗転し切ってから止める**ので、無音の間ができません
	SoundPlayer* sound = SoundPlayer::GetInstance();
	sound->SetBgmDuck(1.0f - rate);

	if (phaseFrame_ >= frames) {
		// 真っ暗になった。ここで曲を切って、戦闘の曲をすぐ始められるようにする
		sound->SetBgmDuck(1.0f);
		sound->StopBgm(0);
		StartBattle(pendingMode_);
	}
}

void SceneManager::UpdateBattle() {
	// **ポーズを先に見ます。** 後にすると、開いた同じフレームに戦場が1回進みます
	if (IsPausePressed()) {
		ChangePhase(Phase::Paused);
		return;
	}

	world_.Update(true);

	// 扉。**戦場は動かしたまま開けます**（止めると、開いた瞬間に敵が飛びます）
	drawsBattleDoors_ = ApplyBattleDoors();

	// 練習は決着しません（`BattleWorld` が常に None を返します）
	if (world_.GetResult() != BattleWorld::Result::None) {
		ChangePhase(Phase::ResultSettle);
	}
}

void SceneManager::UpdatePaused() {
	// **戦場は動かしません。** `Update` を呼ばず、描くだけです
	banner_.Apply(layout_.pauseBanner);
	veil_.Apply(layout_.pauseVeil);
	ApplyMenu(layout_.pauseMenuTextures, kPauseItemCount);

	// もう一度押したら閉じる。メニューを開くのと同じボタンで戻れるほうが手が迷いません
	if (phaseFrame_ > 1 && IsPausePressed()) {
		SoundPlayer::GetInstance()->Play("se_ui_pause_close");
		ChangePhase(Phase::Battle);
		return;
	}

	const int decided = menu_.Update();
	if (decided < 0) {
		return;
	}

	switch (decided) {
	case kPauseResume:
		ChangePhase(Phase::Battle);
		break;
	case kPauseToTitle:
		ChangePhase(Phase::TitleAttract);
		break;
	}
}

void SceneManager::UpdateResultSettle() {
	// **入力だけ止めて、戦場は動かし続けます。** 爆発も飛んでいる弾も進みます
	world_.Update(false);

	const bool isClear = (world_.GetResult() == BattleWorld::Result::Clear);
	banner_.Apply(isClear ? layout_.resultClear : layout_.resultFailed);
	drawsResultVeil_ = ApplyResultVeil();

	if (phaseFrame_ >= layout_.resultSettleFrames) {
		ChangePhase(Phase::ResultMenu);
	}
}

void SceneManager::UpdateResultMenu() {
	// **ここから戦場を止めます。** Update を呼ばず、描くだけにします
	const bool isClear = (world_.GetResult() == BattleWorld::Result::Clear);
	banner_.Apply(isClear ? layout_.resultClear : layout_.resultFailed);
	// 決着から数え続けているので、ここへ来た時点の濃さから滑らかに続きます
	drawsResultVeil_ = ApplyResultVeil();
	ApplyMenu(layout_.resultMenuTextures, kResultItemCount);

	const int decided = menu_.Update();
	if (decided < 0) {
		return;
	}

	switch (decided) {
	case kResultRetry:
		// 種を進めるので、同じ配置の繰り返しにはなりません
		StartBattle(BattleWorld::Mode::Battle);
		break;
	case kResultToTitle:
		ChangePhase(Phase::TitleAttract);
		break;
	}
}

bool SceneManager::ApplyResultVeil() {
	++resultVeilFrame_;

	const float target = layout_.resultVeil.color.w;
	if (target <= 0.0f) {
		return false; // 幕そのものが要らない設定
	}

	// 行き先まで寄せる割合。**行き着いたらそこで止まります**（真っ黒にはしません）
	float rate = 1.0f;
	if (layout_.resultVeilFrames > 0) {
		rate = static_cast<float>(resultVeilFrame_) / static_cast<float>(layout_.resultVeilFrames);
		rate = std::clamp(rate, 0.0f, 1.0f);
		// 入りと終わりを緩める。一定速度で濃くすると、始まりと止まりが目に付きます
		rate = rate * rate * (3.0f - 2.0f * rate);
	}

	SceneRect rect = layout_.resultVeil;
	rect.color.w = target * rate;
	veil_.Apply(rect);
	return rect.color.w > 0.0f;
}

bool SceneManager::ApplyBattleDoors() {
	const int frames = layout_.battleDoorFrames;
	if (frames <= 0 || doorFrame_ > frames) {
		return false; // 開き切っている。**描かない**
	}

	// 減速しながら開く（行き過ぎは無し。扉が戻って見えます）
	const float rate = OpenRate(doorFrame_, frames, 0.0f);
	++doorFrame_;

	// 開いた距離。**片方の高さがそのまま開く距離**です（画面の半分ずつ外へ）
	const float offset = layout_.battleDoor.size.y * rate;

	// 上は上へ、下は下へ。真ん中から割れて見えます
	SceneRect top = layout_.battleDoor;
	top.position.y -= offset;
	battleDoors_[0].Apply(top);

	SceneRect bottom = layout_.battleDoor;
	bottom.position.y += layout_.battleDoor.size.y + offset;
	battleDoors_[1].Apply(bottom);

	return true;
}

void SceneManager::ApplyMenu(const std::string* textures, int count) {
	// 右下の「決定」。**メニューのある画面にだけ出したい**ので、ここに置いています
	// （タイトルのメニュー・ポーズ・結果の3画面ともこの関数を通ります）
	{
		SceneRect rect = layout_.decideGuide;
		const std::string& texture = layout_.decideTextures[menu_.UsesGamepad() ? 1 : 0];
		if (!texture.empty()) {
			rect.texture = texture;
		}
		// 絵が無いなら描かない。**案内が無いのに枠だけ出ていると意味が読めません**
		drawsDecideGuide_ = !rect.texture.empty();
		decideGuide_.Apply(rect);
	}

	menuItemCount_ = (count < static_cast<int>(menuItems_.size()))
		? count
		: static_cast<int>(menuItems_.size());

	for (int i = 0; i < menuItemCount_; ++i) {
		SceneRect rect = layout_.menuItem;
		rect.position.x += i * layout_.menuRowOffset.x;
		rect.position.y += i * layout_.menuRowOffset.y;

		// 項目ごとの絵。空なら menuItem の絵（＝白い矩形）のまま
		if (!textures[i].empty()) {
			rect.texture = textures[i];
		}

		// 絵を項目ごとに分けるまでは、色だけが「どれを選んでいるか」の手がかりです
		rect.color = menu_.IsSelected(i) ? layout_.menuSelectedColor : layout_.menuNormalColor;

		// 中心を動かさずに広げる。**1つずつ遅らせて、順に開いて見えるようにする**
		const int openFrame = phaseFrame_ - i * layout_.menuOpenDelayFrames;
		const float rate = OpenRate(openFrame, layout_.menuOpenFrames, layout_.menuOpenOvershoot);

		// 高さは既定では開かない（字が横長なので、横だけのほうが読み始めが早い）
		const float heightRate = 1.0f + (rate - 1.0f) * layout_.menuOpenHeightRate;

		const MyMath::Vector2 full = rect.size;
		rect.size = { full.x * rate, full.y * heightRate };
		// 縮んだぶんの半分だけ寄せると、中心が動かない
		rect.position.x += (full.x - rect.size.x) * 0.5f;
		rect.position.y += (full.y - rect.size.y) * 0.5f;

		menuItems_[static_cast<size_t>(i)].Apply(rect);
	}
}

void SceneManager::Draw() {
	// 戦場を先に。UIはその上へ重ねます
	if (drawsWorld_) {
		world_.Draw();
	} else {
		// 戦場を描かないのはタイトルの2つだけ。**`.glb` が無ければ何もしません**
		titleStage_.Draw();
	}

	Sprite::PreDraw();

	switch (phase_) {
	case Phase::TitleAttract:
		banner_.Draw();
		prompt_.Draw();
		break;

	case Phase::TitleMenu:
	case Phase::TitleFadeOut:
		banner_.Draw();
		break;

	case Phase::ResultSettle:
	case Phase::ResultMenu:
		// 幕が先。**戦場とHUDを沈めて、見出しとメニューをその上へ**
		if (drawsResultVeil_) { veil_.Draw(); }
		banner_.Draw();
		break;

	case Phase::Paused:
		// 幕が先。見出しとメニューはその上へ
		veil_.Draw();
		banner_.Draw();
		break;

	case Phase::Battle:
		break;
	}

	for (int i = 0; i < menuItemCount_; ++i) {
		menuItems_[static_cast<size_t>(i)].Draw();
	}

	// 決定の案内。**項目が出ている画面だけ**（`menuItemCount_` が立つのはその3画面です）
	if (menuItemCount_ > 0 && drawsDecideGuide_) {
		decideGuide_.Draw();
	}

	// --- 移り変わりの演出は最後。**HUDも含めて全部の上に重ねます** ---
	if (phase_ == Phase::TitleFadeOut) {
		transitionVeil_.Draw();
	}
	if (phase_ == Phase::Battle && drawsBattleDoors_) {
		battleDoors_[0].Draw();
		battleDoors_[1].Draw();
	}

	Sprite::PostDraw();
}

void SceneManager::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	const char* phaseName = "?";
	switch (phase_) {
	case Phase::TitleAttract: phaseName = "Title (attract)"; break;
	case Phase::TitleMenu:    phaseName = "Title (menu)";    break;
	case Phase::TitleFadeOut: phaseName = "Title (fade)";    break;
	case Phase::Battle:       phaseName = "Battle";          break;
	case Phase::Paused:       phaseName = "Paused";          break;
	case Phase::ResultSettle: phaseName = "Result (settle)"; break;
	case Phase::ResultMenu:   phaseName = "Result (menu)";   break;
	}

	ImGui::Begin("Scene");
	ImGui::Text("Phase : %s  (%d F)", phaseName, phaseFrame_);
	ImGui::Text("Cursor: %d / %d", menu_.GetCursor(), menu_.GetItemCount());

	// 音は画面をまたいで鳴るので、戦場のパネルではなくここに出します。
	// **今の曲は畳んでも見えます**（音源が揃うまでは、鳴っている証拠がこれだけです）
	SoundPlayer::GetInstance()->DrawImGui();

	// 画面を作っている途中に、毎回タイトルから辿るのは手間なので飛べるようにする
	ImGui::SeparatorText("Jump");
	if (ImGui::Button("Title")) { ChangePhase(Phase::TitleAttract); }
	ImGui::SameLine();
	if (ImGui::Button("Battle")) { StartBattle(BattleWorld::Mode::Battle); }
	ImGui::SameLine();
	if (ImGui::Button("Practice")) { StartBattle(BattleWorld::Mode::Practice); }

	// 絵を書き出し直した後に、ゲームを終わらせずに読み直せるようにしておく
	ImGui::SeparatorText("Title Stage");
	if (ImGui::Button("Reload Title Stage")) { titleStage_.Reload(layout_.titleStage); }
	ImGui::SameLine();
	if (titleStage_.IsReady()) {
		ImGui::TextDisabled("%s", titleStage_.GetLoadedPath().c_str());
	} else {
		ImGui::TextDisabled("not loaded (resources/%s/%s.glb)",
			layout_.titleStage.model.c_str(), layout_.titleStage.model.c_str());
	}

	if (ImGui::CollapsingHeader("Scene Layout")) {
		if (ImGui::Button("Save Layout")) { SceneLayout::Save(layout_, kLayoutPath); }
		ImGui::SameLine();
		if (ImGui::Button("Reload Layout")) { SceneLayout::Load(layout_, kLayoutPath); }
		ImGui::SameLine();
		if (ImGui::Button("Reset Layout")) { layout_ = SceneLayout{}; }
		ImGui::TextDisabled("%s", kLayoutPath);

		layout_.DrawImGui();
	}
	ImGui::End();

	// 戦場のデバッグ表示は今までどおり
	world_.DrawImGui();
#endif
}
