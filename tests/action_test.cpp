// M2のアクション層をゲーム抜きで走らせる検証用ハーネス。
// ActionSystem / ActionTable が描画に依存していないことが前提で成立している。
#include "Game/Action/ActionSystem.h"
#include <cstdio>
#include <vector>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

/// 撃たれた弾を記録するだけのダミー
class RecordingSpawner : public IBulletSpawner {
public:
	std::vector<FireRequest> shots;

	bool Fire(const FireRequest& request) override {
		shots.push_back(request);
		return true;
	}
};

class FixedTarget : public IHittable {
public:
	MyMath::Vector3 position{ 0.0f, 5.0f, 50.0f };
	MyMath::Vector3 GetCenterPosition() const override { return position; }
	float GetHitRadius() const override { return 3.0f; }
	bool IsHittable() const override { return true; }
	void ApplyHit(const HitInfo&) override {}
};

int main() {
	const ActionTable* table = ActionTable::Acquire("OO_run");
	const ActionData* shot = table->Find(ActionInput::Shot);
	if (!shot) {
		std::printf("[FAIL]  MainShot not found in table\n");
		return 1;
	}
	std::printf("loaded: %s  startup=%d active=%d recovery=%d ammo=%d reload=%d cancelFrom=%d\n\n",
		shot->name.c_str(), shot->startup, shot->active, shot->recovery,
		shot->ammoMax, shot->reloadFrames, shot->cancelFrom);

	RecordingSpawner spawner;
	FixedTarget target;

	ActionSystem::Context context;
	context.bullets = &spawner;
	context.target = &target;
	context.isRedLock = true;
	context.position = { 0.0f, 0.0f, 0.0f };
	context.facingYaw = 0.0f;

	InputCommand idle;
	InputCommand pressShot;
	pressShot.shotTrigger = true;

	// --- 1. 発生フレームぶん待ってから撃たれる ---
	{
		ActionSystem action;
		action.Initialize(table);

		action.Update(pressShot, context);           // 入力を受けたフレーム
		Check(action.GetActionFrame() == 1, "入力フレームが技の1フレーム目になる");
		Check(spawner.shots.empty(), "入力フレームではまだ発射されない");
		Check(action.GetPhase() == ActionSystem::Phase::Startup, "入力直後は Startup");

		// 発生の1つ手前のフレームまで進める
		while (action.GetActionFrame() < shot->startup - 1) {
			action.Update(idle, context);
		}
		Check(spawner.shots.empty(), "発生フレームの手前までは発射されない");

		action.Update(idle, context);
		Check(action.GetActionFrame() == shot->startup, "発射は技の startup フレーム目");
		Check(spawner.shots.size() == 1, "発生フレームちょうどで1発だけ発射される");
		Check(action.GetPhase() == ActionSystem::Phase::Active, "発射時は Active");
	}

	// --- 2. 硬直が明けるまで次を撃てない ---
	{
		spawner.shots.clear();
		ActionSystem action;
		action.Initialize(table);

		// 技が終わるまで押しっぱなしにしても、発射は1回きり
		for (int i = 0; i < shot->TotalFrames(); ++i) {
			action.Update(pressShot, context);
		}
		Check(spawner.shots.size() == 1, "技中に入力を重ねても発射は1回だけ");
		Check(!action.IsBusy(), "TotalFrames ぶん回すと技が終わっている");

		// 終わった次のフレームからは次が出せる
		action.Update(pressShot, context);
		Check(action.IsBusy(), "硬直明けの次フレームで次の技に入れる");
		while (action.GetActionFrame() < shot->startup) {
			action.Update(idle, context);
		}
		Check(spawner.shots.size() == 2, "硬直明けには次が撃てる");
	}

	// --- 3. 撃つたびに弾が減り、撃ち切ると出せなくなる ---
	{
		ActionSystem action;
		action.Initialize(table);
		Check(action.GetAmmo(ActionInput::Shot) == shot->ammoMax, "開幕は満タン");

		action.Update(pressShot, context);
		Check(action.GetAmmo(ActionInput::Shot) == shot->ammoMax - 1, "1回出すと1発減る");

		// 撃ち続けて「弾切れ かつ 技も終わっている」瞬間を捕まえる。
		// 常時リロードが裏で回っているので、回数で決め打ちせず状態が来るのを待つ
		bool caughtEmpty = false;
		for (int frame = 0; frame < 100000 && !caughtEmpty; ++frame) {
			if (action.GetAmmo(ActionInput::Shot) == 0 && !action.IsBusy()) {
				spawner.shots.clear();
				action.Update(pressShot, context);
				Check(!action.IsBusy(), "弾切れ中は技が始まらない");
				Check(spawner.shots.empty(), "弾切れ中は弾も出ない");
				caughtEmpty = true;
			} else {
				action.Update(pressShot, context);
			}
		}
		Check(caughtEmpty, "撃ち続ければ弾切れの状態になる");
	}

	// --- 4. リロードで弾が戻る ---
	{
		ActionSystem action;
		action.Initialize(table);

		action.Update(pressShot, context);
		int afterShot = action.GetAmmo(ActionInput::Shot);

		// リロード時間ぶん何もせずに待つ
		for (int frame = 0; frame < shot->reloadFrames; ++frame) {
			action.Update(idle, context);
		}
		Check(action.GetAmmo(ActionInput::Shot) == afterShot + 1, "reloadFrames 後に1発戻る");
		Check(action.GetAmmo(ActionInput::Shot) == shot->ammoMax, "満タンまで戻っている");

		// 満タンを超えて増えない
		for (int frame = 0; frame < shot->reloadFrames * 2; ++frame) {
			action.Update(idle, context);
		}
		Check(action.GetAmmo(ActionInput::Shot) == shot->ammoMax, "満タンを超えて増えない");
	}

	// --- 5. canMove による移動入力の扱い ---
	{
		InputCommand moving;
		moving.move = { 1.0f, 0.0f };
		moving.shotTrigger = true;

		// 実データ側。メイン射撃は歩きながら撃てる想定
		Check(shot->canMove, "JSONのメイン射撃は canMove になっている");

		ActionSystem action;
		action.Initialize(table);
		Check(action.FilterCommand(moving).move.x == 1.0f, "技を出す前は移動入力が通る");

		action.Update(moving, context);
		Check(action.IsBusy(), "技は始まっている");
		Check(action.FilterCommand(moving).move.x == 1.0f, "canMove の技は撃ちながら動ける");

		// 伏せる側の経路も確かめる。
		// JSONが無い機体名を渡すと canMove=false の既定値の技表が返る
		const ActionTable* fallback = ActionTable::Acquire("__no_such_model_for_test__");
		const ActionData* fallbackShot = fallback->Find(ActionInput::Shot);
		Check(fallbackShot != nullptr, "JSONが無くても既定の技表が返る");
		Check(fallbackShot && !fallbackShot->canMove, "既定の技は canMove ではない");

		ActionSystem locked;
		locked.Initialize(fallback);
		locked.Update(moving, context);
		Check(locked.FilterCommand(moving).move.x == 0.0f, "canMove でない技は移動入力が伏せられる");

		for (int i = 0; i < fallbackShot->TotalFrames(); ++i) {
			locked.Update(idle, context);
		}
		Check(locked.FilterCommand(moving).move.x == 1.0f, "技が終われば移動入力が戻る");
	}

	// --- 6. キャンセル可能フレームの前後 ---
	{
		InputCommand step;
		step.stepTrigger = true;

		// ステップ入力が cancelFrom の1つ前のフレームに乗るように進める
		ActionSystem early;
		early.Initialize(table);
		early.Update(pressShot, context);
		while (early.GetActionFrame() < shot->cancelFrom - 2) {
			early.Update(idle, context);
		}
		early.Update(step, context);
		Check(early.GetActionFrame() == shot->cancelFrom - 1, "cancelFrom の1つ前にいる");
		Check(early.IsBusy(), "cancelFrom より前ではキャンセルできない");

		// ステップ入力が cancelFrom ちょうどに乗るように進める
		ActionSystem late;
		late.Initialize(table);
		late.Update(pressShot, context);
		while (late.GetActionFrame() < shot->cancelFrom - 1) {
			late.Update(idle, context);
		}
		late.Update(step, context);
		Check(!late.IsBusy(), "cancelFrom 以降はステップでキャンセルできる");

		// キャンセル成立と同時に移動入力の抑制も解けていること。
		// ここが効いていないと、同じフレームで Locomotion がステップに入れない
		InputCommand stepWithMove = step;
		stepWithMove.move = { 1.0f, 0.0f };
		Check(late.FilterCommand(stepWithMove).move.x == 1.0f,
			"キャンセルした瞬間に移動入力の抑制も解ける");
	}

	// --- 7. 緑ロックでは誘導が切れる ---
	{
		spawner.shots.clear();
		ActionSystem action;
		action.Initialize(table);

		ActionSystem::Context green = context;
		green.isRedLock = false;

		action.Update(pressShot, green);
		while (action.GetActionFrame() < shot->startup) {
			action.Update(idle, green);
		}
		Check(spawner.shots.size() == 1, "緑ロックでも弾は出る");
		Check(spawner.shots.back().spec.homing == 0.0f, "緑ロックでは誘導が0になる");
		Check(spawner.shots.back().target == nullptr, "緑ロックでは誘導先を持たない");
	}

	// --- 8. 着地硬直中は技を出せない ---
	{
		spawner.shots.clear();
		ActionSystem action;
		action.Initialize(table);

		ActionSystem::Context locked = context;
		locked.isActionLocked = true;

		for (int i = 0; i < shot->TotalFrames() + 5; ++i) {
			action.Update(pressShot, locked);
		}
		Check(spawner.shots.empty(), "行動不能中は技が出ない");
	}

	// --- 9. 撃った本人が弾に乗る（自分の弾に当たらないため） ---
	{
		spawner.shots.clear();
		ActionSystem action;
		action.Initialize(table);

		FixedTarget self;
		ActionSystem::Context owned = context;
		owned.owner = &self;

		action.Update(pressShot, owned);
		while (action.GetActionFrame() < shot->startup) {
			action.Update(idle, owned);
		}
		Check(spawner.shots.size() == 1, "弾が出ている");
		Check(spawner.shots.back().owner == &self, "撃った本人が弾に記録される");
		Check(spawner.shots.back().damage == shot->damage, "技のダメージが弾へ渡る");
		Check(spawner.shots.back().downValue == shot->downValue, "技のダウン値が弾へ渡る");
		Check(spawner.shots.back().causesDown == shot->causesDown, "技のダウン指定が弾へ渡る");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
