// M2のアクション層をゲーム抜きで走らせる検証用ハーネス。
// ActionSystem / ActionTable が描画に依存していないことが前提で成立している。
#include "Game/Action/ActionSystem.h"
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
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
	// 殴る側（melee.owner）として使うので自機側。HitRecorder が敵側になる
	Team GetTeam() const override { return Team::Player; }
	void ApplyHit(const HitInfo&) override {}
};

/// ボーンの位置を決め打ちで返すだけのダミー。
/// ActionSystem は Model を知らないので、検証にはこれで足りる
class FakeJoints : public IJointMatrixProvider {
public:
	void Add(const std::string& name, float x, float y, float z) {
		MyMath::Matrix4x4 matrix = MyMath::MakeIdentity4x4();
		matrix.m[3][0] = x;
		matrix.m[3][1] = y;
		matrix.m[3][2] = z;
		entries_[name] = matrix;
	}

	bool TryGetJointWorldMatrix(const std::string& name, MyMath::Matrix4x4& out) const override {
		auto found = entries_.find(name);
		if (found == entries_.end()) {
			return false;
		}
		out = found->second;
		return true;
	}

private:
	std::map<std::string, MyMath::Matrix4x4> entries_;
};

/// 殴られたことを記録するだけのダミー
class HitRecorder : public IHittable {
public:
	MyMath::Vector3 position{ 0.0f, 5.0f, 7.0f };
	bool hittable = true;
	/// 味方判定の検証で切り替える。既定は「殴る側（Player）から見た敵」
	Team team = Team::Enemy;
	std::vector<HitInfo> hits;

	MyMath::Vector3 GetCenterPosition() const override { return position; }
	float GetHitRadius() const override { return 3.0f; }
	bool IsHittable() const override { return hittable; }
	Team GetTeam() const override { return team; }
	void ApplyHit(const HitInfo& hit) override { hits.push_back(hit); }
};

int main() {
	const ActionTable* table = ActionTable::Acquire("OO_Frame");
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
	InputCommand pressMelee;
	pressMelee.meleeTrigger = true;

	auto byName = [table](const char* name) -> const ActionData* {
		int index = table->IndexOfName(name);
		return (index >= 0) ? &table->Get(static_cast<size_t>(index)) : nullptr;
	};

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

	// --- 4.5 「次の1発が戻るまで」の進捗（HUDのリロード表示が読む） ---
	{
		ActionSystem action;
		action.Initialize(table);

		Check(action.GetReloadRate(ActionInput::Shot) == 0.0f, "満タンならリロードの進捗は0");
		Check(action.GetReloadRate(ActionInput::Melee) == 0.0f, "弾数無限の技は進捗を持たない");

		action.Update(pressShot, context);

		int half = shot->reloadFrames / 2;
		for (int frame = 0; frame < half; ++frame) {
			action.Update(idle, context);
		}
		float expected = static_cast<float>(half) / static_cast<float>(shot->reloadFrames);
		Check(std::fabs(action.GetReloadRate(ActionInput::Shot) - expected) < 0.001f,
			"撃った後は進捗が進む");

		for (int frame = 0; frame < shot->reloadFrames - half; ++frame) {
			action.Update(idle, context);
		}
		Check(action.GetReloadRate(ActionInput::Shot) == 0.0f, "満タンに戻れば進捗も0へ戻る");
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
		Check(spawner.shots.back().reaction == shot->GetReaction(), "技の被弾反応が弾へ渡る");
	}

	// ============================================================
	// ここから M5（格闘）
	// ============================================================

	const ActionData* n1 = byName("MeleeN1");
	const ActionData* n2 = byName("MeleeN2");
	const ActionData* n3 = byName("MeleeN3");
	if (!n1 || !n2 || !n3) {
		std::printf("[FAIL]  MeleeN1/N2/N3 not found in table\n");
		return g_failed + 1;
	}
	std::printf("\nloaded: %s startup=%d active=%d recovery=%d derive=%d-%d -> %s\n\n",
		n1->name.c_str(), n1->startup, n1->active, n1->recovery,
		n1->deriveFrom, n1->deriveUntil, n1->next.c_str());

	// 殴られ役を1体置いた文脈。刀身の届く距離に立たせてある
	HitRecorder enemy;
	std::vector<IHittable*> targets = { &enemy };
	FixedTarget self;

	ActionSystem::Context melee = context;
	melee.hittables = &targets;
	melee.target = &enemy;
	melee.owner = &self;

	// --- 10. 格闘は弾ではなく近接判定で当たる ---
	{
		Check(n1->melee.enabled, "MeleeN1 は近接判定を持つ");

		enemy.hits.clear();
		spawner.shots.clear();
		ActionSystem action;
		action.Initialize(table);

		action.Update(pressMelee, melee);
		Check(action.IsBusy(), "格闘ボタンで技が始まる");
		Check(enemy.hits.empty(), "発生の前は当たらない");

		while (action.GetActionFrame() < n1->startup) {
			action.Update(idle, melee);
		}
		Check(enemy.hits.size() == 1, "startup フレームちょうどで当たる");
		Check(spawner.shots.empty(), "格闘は弾を撃たない");
		Check(enemy.hits.back().damage == n1->damage, "技のダメージが渡る");
		Check(enemy.hits.back().downValue == n1->downValue, "技のダウン値が渡る");
	}

	// --- 11. 1段では1回しか当たらない ---
	{
		enemy.hits.clear();
		ActionSystem action;
		action.Initialize(table);

		// 相手は判定の中に立ち続けているが、持続の間ずっと当たってはいけない
		action.Update(pressMelee, melee);
		// 突進のぶんだけ技の全長が距離で変わるので、終わるまで回す（上限は保険）
		int guard = 0;
		while (action.IsBusy() && guard++ < 400) {
			action.Update(idle, melee);
		}
		Check(enemy.hits.size() == 1, "持続の間ずっと重なっていても1回だけ当たる");
		Check(!action.IsBusy(), "派生しなければ1段で終わる");
	}

	// --- 12. 射程の外には当たらない ---
	{
		enemy.hits.clear();
		HitRecorder distant;
		distant.position = { 0.0f, 5.0f, 40.0f };
		std::vector<IHittable*> farTargets = { &distant };

		ActionSystem::Context missing = melee;
		missing.hittables = &farTargets;
		// 誘導先を外しておく。突進で寄られると「届かない」の検証にならない
		missing.target = nullptr;

		ActionSystem action;
		action.Initialize(table);
		action.Update(pressMelee, missing);
		// 突進のぶんだけ技の全長が距離で変わるので、終わるまで回す（上限は保険）
		int guard = 0;
		while (action.IsBusy() && guard++ < 400) {
			action.Update(idle, missing);
		}
		Check(distant.hits.empty(), "判定の外にいる相手には当たらない");
	}

	// --- 13. 受付の中で押せば次の段へ派生する ---
	{
		ActionSystem action;
		action.Initialize(table);

		action.Update(pressMelee, melee);
		Check(action.GetCurrentAction() == n1, "1段目から始まる");

		// 受付が開くフレームちょうどに押す
		while (action.GetActionFrame() < n1->deriveFrom - 1) {
			action.Update(idle, melee);
		}
		action.Update(pressMelee, melee);
		Check(action.GetCurrentAction() == n2, "受付内の入力で2段目へ派生する");
		Check(action.GetActionFrame() == 0, "派生した技は斬りかかりのフレームを数え直す");
		// 既に刃の届く距離にいるので、突進は同じフレームのうちに終わって斬りかかりへ入る。
		// 遠い相手に派生したときは突進が伸びる（18の検証）
		Check(action.GetPhase() == ActionSystem::Phase::Startup, "届いている相手には突進を挟まない");

		// 3段目まで繋がること
		while (action.GetActionFrame() < n2->deriveFrom - 1) {
			action.Update(idle, melee);
		}
		action.Update(pressMelee, melee);
		Check(action.GetCurrentAction() == n3, "2段目から3段目へ繋がる");
		Check(n3->next.empty(), "3段目に派生先は無い");
	}

	// --- 14. 1回の押下で連撃が最後まで出てしまわない ---
	{
		ActionSystem action;
		action.Initialize(table);

		// 技を始めた押下そのものを先行入力に数えてしまうと、ここで2段目が出る
		action.Update(pressMelee, melee);
		// 突進のぶんだけ技の全長が距離で変わるので、終わるまで回す（上限は保険）
		int guard = 0;
		while (action.IsBusy() && guard++ < 400) {
			action.Update(idle, melee);
		}
		Check(!action.IsBusy(), "1回押しただけでは1段で終わる");
	}

	// --- 15. 受付より前の入力は溜めておいて、開いた瞬間に出す（先行入力） ---
	{
		ActionSystem action;
		action.Initialize(table);

		action.Update(pressMelee, melee); // 1F: 1段目の開始
		action.Update(pressMelee, melee); // 2F: 受付のはるか手前で押す
		Check(action.GetCurrentAction() == n1, "受付の手前ではまだ派生しない");

		// 突進を挟むので Update の回数ではなく、斬りかかりからのフレームで見る
		int firedAt = 0;
		int guard = 0;
		while (action.GetCurrentAction() == n1 && guard++ < 200) {
			firedAt = action.GetActionFrame() + 1; // この Update で進むフレーム
			action.Update(idle, melee);
		}
		Check(action.GetCurrentAction() == n2, "溜めた入力で派生する");
		Check(firedAt == n1->deriveFrom, "受付が開いたフレームちょうどで出る");
	}

	// --- 16. 受付を過ぎた入力は捨てる ---
	{
		ActionSystem action;
		action.Initialize(table);

		action.Update(pressMelee, melee);
		while (action.GetActionFrame() < n1->deriveUntil) {
			action.Update(idle, melee);
		}
		action.Update(pressMelee, melee);
		Check(action.GetActionFrame() == n1->deriveUntil + 1, "受付の1フレーム後にいる");
		Check(action.GetCurrentAction() == n1, "受付を過ぎたら派生しない");

		// 捨てた入力が次の技として蘇らないこと
		while (action.IsBusy()) {
			action.Update(idle, melee);
		}
		Check(!action.IsBusy(), "技は終わっている");
		action.Update(idle, melee);
		Check(!action.IsBusy(), "捨てた入力で勝手に次が出ない");
	}

	// --- 17. 2段目以降はボタンから直接は出せない ---
	{
		Check(n2->derivedOnly, "MeleeN2 は派生専用");
		Check(n3->derivedOnly, "MeleeN3 は派生専用");
		Check(table->IndexOf(ActionInput::Melee) == table->IndexOfName("MeleeN1"),
			"格闘ボタンで出るのは1段目だけ");
	}

	// --- 18. 突進は相手に届くまで伸びる ---
	{
		MyMath::Vector3 velocity{};
		HitRecorder distant;
		distant.position = { 0.0f, 5.0f, 25.0f }; // 突進が要る距離
		std::vector<IHittable*> distantTargets = { &distant };

		ActionSystem::Context approach = melee;
		approach.hittables = &distantTargets;
		approach.target = &distant;

		ActionSystem action;
		action.Initialize(table);

		action.Update(pressMelee, approach);
		Check(action.GetPhase() == ActionSystem::Phase::Advance, "格闘は突進から始まる");
		Check(action.GetAdvanceVelocity(velocity), "出だしから突進する");
		Check(velocity.z > 0.0f, "対象のいる方向へ進む");
		Check(MyMath::Length(velocity) <= n1->advance.speed + 0.0001f,
			"1フレームの移動量は advance.speed を超えない");
		Check(action.GetActionFrame() == 0, "突進中は斬りかかりのフレームが進まない");

		// 実際に動かすのは Locomotion なので、ここでは突進の速度を手で積む
		int frames = 0;
		while (action.GetPhase() == ActionSystem::Phase::Advance && frames < 300) {
			if (action.GetAdvanceVelocity(velocity)) {
				approach.position = approach.position + velocity;
			}
			action.Update(idle, approach);
			++frames;
		}
		Check(action.GetPhase() == ActionSystem::Phase::Startup, "届いたら斬りかかりへ移る");
		Check(frames < n1->advance.frames, "上限を待たずに、届いた時点で打ち切られる");
		Check(action.GetActionFrame() <= 1, "斬りかかりは1フレーム目から数え直す");

		float reached = MyMath::Length(distant.GetCenterPosition() - approach.position);
		Check(reached < 25.0f, "相手のところまで実際に詰めている");
	}

	// --- 18b. 追えない相手には伸びない ---
	{
		// ロックが無い（正面へ空振りする）
		ActionSystem::Context noTarget = melee;
		noTarget.target = nullptr;

		ActionSystem action;
		action.Initialize(table);
		action.Update(pressMelee, noTarget);
		action.Update(idle, noTarget);
		Check(action.GetPhase() != ActionSystem::Phase::Advance,
			"ロックが無ければ突進を伸ばさない");

		// maxRange の外にいる相手も追わない
		HitRecorder tooFar;
		tooFar.position = { 0.0f, 5.0f, 500.0f };
		std::vector<IHittable*> farTargets = { &tooFar };

		ActionSystem::Context outOfRange = melee;
		outOfRange.hittables = &farTargets;
		outOfRange.target = &tooFar;

		ActionSystem far;
		far.Initialize(table);
		far.Update(pressMelee, outOfRange);
		far.Update(idle, outOfRange);
		Check(far.GetPhase() != ActionSystem::Phase::Advance,
			"maxRange の外の相手には伸びない");
	}
	// --- 19. 高さの違う相手には上下にも進む ---
	{
		MyMath::Vector3 velocity{};

		// 距離は maxRange から作る。固定値で書くと、JSONで射程を詰めた瞬間に
		// 「射程外なので伸びない」の検証にすり替わって、上下の追尾を見なくなる
		const float reach = n1->advance.maxRange * 0.5f;

		HitRecorder grounded;
		grounded.position = { 0.0f, 5.0f, reach * 0.5f }; // 地上に立っている相手の中心
		std::vector<IHittable*> groundTargets = { &grounded };

		// 浮いたまま格闘を振ったとき、水平にしか進まないと相手の頭上を素通りする
		ActionSystem::Context airborne = melee;
		airborne.hittables = &groundTargets;
		airborne.target = &grounded;
		airborne.position = { 0.0f, reach, 0.0f };

		ActionSystem falling;
		falling.Initialize(table);
		falling.Update(pressMelee, airborne);
		Check(falling.GetAdvanceVelocity(velocity), "浮いていても突進する");
		Check(velocity.y < 0.0f, "地上の相手へ向かって降りていく");
		Check(velocity.z > 0.0f, "同時に前へも詰める");

		// 逆に相手が上にいるなら上がっていくこと
		HitRecorder above;
		above.position = { 0.0f, 5.0f + reach, reach * 0.5f };
		std::vector<IHittable*> aboveTargets = { &above };

		ActionSystem::Context lookingUp = melee;
		lookingUp.hittables = &aboveTargets;
		lookingUp.target = &above;

		ActionSystem rising;
		rising.Initialize(table);
		rising.Update(pressMelee, lookingUp);
		Check(rising.GetAdvanceVelocity(velocity), "上にいる相手へも突進する");
		Check(velocity.y > 0.0f, "浮いている相手へ向かって上がっていく");
	}

	// --- 20. 突進が止まる位置まで詰めれば判定が届く ---
	{
		// stopDistance が melee.radius + 相手の半径 より大きいと、突進が止まった位置に
		// 判定が届かず永久に当たらなくなる。JSONの値がその関係を守っているか見る
		const float targetRadius = 3.0f; // HitRecorder の当たり判定半径
		Check(n1->advance.stopDistance < n1->melee.radius + targetRadius,
			"MeleeN1 は突進が止まる位置で判定が届く");
		Check(n2->advance.stopDistance < n2->melee.radius + targetRadius,
			"MeleeN2 は突進が止まる位置で判定が届く");
		Check(n3->advance.stopDistance < n3->melee.radius + targetRadius,
			"MeleeN3 は突進が止まる位置で判定が届く");
	}

	// --- 22. 下がっていく相手でも突進は終わる（無限追尾にならない） ---
	{
		// よろけた相手は押し戻される。踏み込みは「残り距離」で頭打ちにしているので、
		// 「stopDistance を割ってから到達」にすると、相手が下がるぶんだけ残り距離が戻り、
		// 差が縮まらないまま突進が上限まで続いてしまう
		HitRecorder retreating;
		retreating.position = { 0.0f, 5.0f, 20.0f };
		std::vector<IHittable*> retreatTargets = { &retreating };

		ActionSystem::Context chase = melee;
		chase.hittables = &retreatTargets;
		chase.target = &retreating;

		ActionSystem action;
		action.Initialize(table);
		action.Update(pressMelee, chase);

		MyMath::Vector3 velocity{};
		int frames = 0;
		while (action.GetPhase() == ActionSystem::Phase::Advance && frames < 300) {
			if (action.GetAdvanceVelocity(velocity)) {
				chase.position = chase.position + velocity;
			}
			retreating.position.z += 0.16f; // よろけて下がっていく
			action.Update(idle, chase);
			++frames;
		}
		Check(action.GetPhase() != ActionSystem::Phase::Advance, "下がっていく相手でも突進は終わる");
		Check(frames < n1->advance.frames, "上限まで伸び続けない（追いつけずに止まらない、が起きない）");
	}

	// --- 21. 近すぎる相手には踏み込まない ---
	{
		MyMath::Vector3 velocity{};
		HitRecorder close;
		close.position = { 0.0f, 5.0f, 3.0f }; // stopDistance より内側
		std::vector<IHittable*> closeTargets = { &close };

		ActionSystem::Context contact = melee;
		contact.hittables = &closeTargets;
		contact.target = &close;

		ActionSystem action;
		action.Initialize(table);
		action.Update(pressMelee, contact);

		Check(action.GetAdvanceVelocity(velocity), "密着でも突進の枠は続く（落下が止まる）");
		Check(MyMath::Length(velocity) == 0.0f, "stopDistance より内側へは踏み込まない");
	}

	// --- 22. 遠すぎる相手は追いかけない ---
	{
		MyMath::Vector3 velocity{};
		HitRecorder distant;
		distant.position = { 0.0f, 5.0f, 200.0f }; // maxRange の外
		std::vector<IHittable*> distantTargets = { &distant };

		ActionSystem::Context outOfRange = melee;
		outOfRange.hittables = &distantTargets;
		outOfRange.target = &distant;
		// 正面へ出たことが分かるように、機体を +X へ向けておく
		outOfRange.facingYaw = 1.57079633f;

		ActionSystem action;
		action.Initialize(table);
		action.Update(pressMelee, outOfRange);

		Check(action.GetAdvanceVelocity(velocity), "空振りでも突進はする");
		Check(velocity.x > 0.5f, "maxRange の外なら相手を追わず正面へ出る");
		Check(velocity.z < 0.5f, "遠い相手の方向へは曲がらない");
	}

	// --- 23. 射撃から格闘へキャンセルできる ---
	{
		// 「突進が挟まらない」ことを見たいので、確実に maxRange の外へ相手を置く。
		// 座標を決め打ちにすると、JSONの maxRange を広げたときにここが釣られて落ちる
		FixedTarget farTarget;
		farTarget.position = { 0.0f, 5.0f, n1->advance.maxRange + 50.0f };
		ActionSystem::Context farContext = context;
		farContext.target = &farTarget;

		// cancelFrom の手前では通らない
		ActionSystem early;
		early.Initialize(table);
		early.Update(pressShot, farContext);
		while (early.GetActionFrame() < shot->cancelFrom - 2) {
			early.Update(idle, farContext);
		}
		early.Update(pressMelee, farContext);
		Check(early.GetCurrentAction() == shot, "cancelFrom より前は格闘へキャンセルできない");

		ActionSystem late;
		late.Initialize(table);
		late.Update(pressShot, farContext);
		while (late.GetActionFrame() < shot->cancelFrom - 1) {
			late.Update(idle, farContext);
		}
		late.Update(pressMelee, farContext);
		Check(late.GetCurrentAction() == n1, "cancelFrom 以降は射撃から格闘へキャンセルできる");
		// 相手が maxRange の外なので伸びない。突進の段階はその場で終わる
		Check(late.GetPhase() == ActionSystem::Phase::Startup, "射程外の相手には突進を挟まない");
		Check(late.GetActionFrame() == 0, "斬りかかりのフレームは突進が終わってから数える");
	}

	// --- 23.5 メイン射撃の硬直をサブ射撃（バルカン）でキャンセルできる ---
	{
		const ActionData* vulcanAction = byName("Vulcan");
		if (!vulcanAction) {
			Check(false, "Vulcan が技表に無い");
		} else {
			InputCommand pressSub;
			pressSub.subTrigger = true;
			pressSub.sub = true;

			// 撃ち終わる前は通らない。cancelFrom(14) は持続(13F)の直後なので、
			// ここが通ると「撃つ前にキャンセルできる」ことになる
			ActionSystem early;
			early.Initialize(table);
			early.Update(pressShot, context);
			while (early.GetActionFrame() < shot->cancelFrom - 2) {
				early.Update(idle, context);
			}
			early.Update(pressSub, context);
			Check(early.GetCurrentAction() == shot, "cancelFrom より前はサブへキャンセルできない");

			// 硬直に入ったらキャンセルできる
			spawner.shots.clear();
			ActionSystem late;
			late.Initialize(table);
			late.Update(pressShot, context);
			while (late.GetActionFrame() < shot->cancelFrom - 1) {
				late.Update(idle, context);
			}
			Check(spawner.shots.size() == 1, "（前提）メイン射撃は撃ち終わっている");
			Check(late.GetPhase() == ActionSystem::Phase::Recovery, "（前提）硬直に入っている");

			late.Update(pressSub, context);
			Check(late.GetCurrentAction() == vulcanAction, "硬直をバルカンでキャンセルできる");
			Check(late.GetActionFrame() == 1, "キャンセル先は1フレーム目から数え直す");

			// 硬直を待たずに出せている＝短縮になっている
			Check(shot->cancelFrom < shot->TotalFrames(), "硬直の途中で出せている（時間の短縮になる）");

			// 弾もちゃんと消費される（撃てない技へは逃げられない）
			Check(late.GetAmmo(ActionInput::Sub) == vulcanAction->ammoMax - 1,
				"キャンセルで出したぶんの弾数が減る");
		}
	}

	// --- 24. 動けない技はステップのトリガーも伏せる ---
	{
		InputCommand stepInput;
		stepInput.stepTrigger = true;
		stepInput.boostDashTrigger = true;

		ActionSystem action;
		action.Initialize(table);
		action.Update(pressMelee, melee);

		// これが通ってしまうと、キャンセルが成立していないフレームでも
		// Locomotion 側だけステップに入れてしまい cancelFrom を書いた意味が無くなる
		Check(!action.FilterCommand(stepInput).stepTrigger, "発生中はステップ入力が Locomotion へ届かない");
		Check(!action.FilterCommand(stepInput).boostDashTrigger, "BD入力も届かない");

		while (action.GetActionFrame() < n1->cancelFrom - 1) {
			action.Update(idle, melee);
		}
		action.Update(stepInput, melee);
		Check(!action.IsBusy(), "cancelFrom 以降はステップキャンセルできる");
		Check(action.FilterCommand(stepInput).stepTrigger, "キャンセル成立後はステップ入力が通る");

		// 動ける技（メイン射撃）の側は今までどおり素通しであること
		ActionSystem shooting;
		shooting.Initialize(table);
		shooting.Update(pressShot, context);
		Check(shooting.FilterCommand(stepInput).stepTrigger, "canMove の技はトリガーを伏せない");
	}

	// --- 25. 被弾で技が途切れたら、溜めた先行入力も消える ---
	{
		ActionSystem action;
		action.Initialize(table);

		action.Update(pressMelee, melee);
		action.Update(pressMelee, melee); // 派生の先行入力を溜める

		ActionSystem::Context hit = melee;
		hit.isActionLocked = true;
		action.Update(idle, hit);
		Check(!action.IsBusy(), "被弾で技が中断される");

		// 硬直が明けた後、押していないのに殴り始めないこと
		for (int i = 0; i < 10; ++i) {
			action.Update(idle, melee);
		}
		Check(!action.IsBusy(), "中断後に溜めていた入力で技が出ない");
	}


	// --- 23. 格闘は技のあいだずっと自分を浮かせ続ける ---
	{
		// 突進が終わった後も保持を要求し続けないと、斬っている最中に落ちて
		// 着地硬直に入り、技がそこで畳まれてしまう
		MyMath::Vector3 velocity{};
		ActionSystem action;
		action.Initialize(table);
		action.Update(pressMelee, melee);

		int guard = 0;
		bool heldEveryFrame = true;
		ActionSystem::Phase seen[4] = {};
		while (action.IsBusy() && guard++ < 400) {
			if (!action.GetAdvanceVelocity(velocity)) {
				heldEveryFrame = false;
			}
			switch (action.GetPhase()) {
			case ActionSystem::Phase::Advance:  seen[0] = ActionSystem::Phase::Advance; break;
			case ActionSystem::Phase::Startup:  seen[1] = ActionSystem::Phase::Startup; break;
			case ActionSystem::Phase::Active:   seen[2] = ActionSystem::Phase::Active; break;
			case ActionSystem::Phase::Recovery: seen[3] = ActionSystem::Phase::Recovery; break;
			default: break;
			}
			action.Update(idle, melee);
		}
		Check(heldEveryFrame, "技のあいだ毎フレーム保持を要求し続ける");
		Check(seen[1] == ActionSystem::Phase::Startup, "（前提）発生も通っている");
		Check(seen[2] == ActionSystem::Phase::Active, "（前提）持続も通っている");
		Check(seen[3] == ActionSystem::Phase::Recovery, "（前提）硬直も通っている");

		// 技が終われば保持もやめる
		// 技が終わったフレームまでは保持が乗っている（判定より先に UpdateAdvance が回るため）。
		// 次のフレームには落ちる
		action.Update(idle, melee);
		Check(!action.GetAdvanceVelocity(velocity), "技が終われば保持もやめる");
	}


	// --- 24. 銃口ボーンが渡されていれば、そこから弾が出る ---
	{
		spawner.shots.clear();
		ActionSystem action;
		action.Initialize(table);

		// 機体からかけ離れた場所にボーンがある、という極端な行列を返す。
		// 機体ローカルのオフセット方式なら絶対に届かない位置
		FakeJoints joints;
		joints.Add("R_hand", 100.0f, 50.0f, -30.0f);

		ActionSystem::Context boned = context;
		boned.joints = &joints;

		action.Update(pressShot, boned);
		while (action.GetPhase() == ActionSystem::Phase::Startup) {
			action.Update(idle, boned);
		}
		Check(spawner.shots.size() == 1, "撃てている");

		const MyMath::Vector3& from = spawner.shots.back().position;
		const MyMath::Vector3& offset = shot->bullet.muzzleOffset;
		Check(std::abs(from.x - (100.0f + offset.x)) < 0.001f, "銃口ボーンの位置から出る");
		Check(std::abs(from.y - (50.0f + offset.y)) < 0.001f, "オフセットはボーンの空間で足される");
		Check(std::abs(from.z - (-30.0f + offset.z)) < 0.001f, "機体の座標には引きずられない");
	}

	// --- 25. 銃口ボーンが無ければ従来のオフセットで撃つ ---
	{
		spawner.shots.clear();
		ActionSystem action;
		action.Initialize(table);

		action.Update(pressShot, context); // joints を渡していない状態
		while (action.GetPhase() == ActionSystem::Phase::Startup) {
			action.Update(idle, context);
		}
		Check(spawner.shots.size() == 1, "撃てている");

		// facingYaw = 0 なので、機体ローカルのオフセットがそのまま乗る
		const MyMath::Vector3& from = spawner.shots.back().position;
		const MyMath::Vector3& offset = shot->bullet.muzzleOffset;
		Check(std::abs(from.y - (context.position.y + offset.y)) < 0.001f,
			"ボーンが無ければ機体からのオフセットに戻る");
	}

	// ============================================================ 連射（Mark.09 の3点バースト）
	{
		const ActionTable* droneTable = ActionTable::Acquire("Mark.09");
		const ActionData* burst = droneTable->Find(ActionInput::Shot);
		if (!burst) {
			Check(false, "Mark.09 の射撃が技表に無い");
		} else {
			std::printf("\nloaded: %s burstCount=%d burstInterval=%d startup=%d active=%d\n\n",
				burst->name.c_str(), burst->bullet.burstCount, burst->bullet.burstInterval,
				burst->startup, burst->active);

			// Rush は一段の突進格闘。OO_Frame の連撃と同じ関係が守られているか見る
			const ActionData* rush = droneTable->Find(ActionInput::Melee);
			if (!rush) {
				Check(false, "Mark.09 の格闘が技表に無い");
			} else {
				const float targetRadius = 3.0f; // HitRecorder の当たり判定半径
				Check(rush->melee.enabled, "Rush は近接判定を持つ");
				Check(rush->advance.stopDistance < rush->melee.radius + targetRadius,
					"Rush は突進が止まる位置で判定が届く");
				Check(!rush->causesDown, "Rush はよろけ止まり（ダウンさせない）");
				Check(rush->next.empty(), "Rush は一段のみ（派生先を持たない）");

				// --- 突進して実際に当たるところまで通す ---
				// 浮遊機体なので、機体の足元(=底面)が floatHeight の高さにいる状態を作る。
				// melee.offset はその底面基準なので、高さの取り合わせがズレていればここで落ちる
				const float droneFloatHeight = 4.0f;  // resources/machines/Mark.09.json
				const float playerCenterHeight = 5.0f;

				HitRecorder victim;
				victim.position = { 0.0f, playerCenterHeight, 40.0f }; // 突進の射程内
				std::vector<IHittable*> victims = { &victim };

				ActionSystem::Context droneContext;
				droneContext.bullets = &spawner;
				droneContext.hittables = &victims;
				droneContext.target = &victim;
				droneContext.isRedLock = true;
				droneContext.position = { 0.0f, droneFloatHeight, 0.0f };
				droneContext.facingYaw = 0.0f;

				ActionSystem action;
				action.Initialize(droneTable);
				action.Update(pressMelee, droneContext);

				// 突進のあいだ、技が指示する速度で機体を動かす（Locomotion の代わり）。
				// 浮遊機体は floatHeight より下へ行けないので、そこは clamp して再現する
				int guard = 0;
				while (action.IsBusy() && victim.hits.empty() && guard++ < 600) {
					MyMath::Vector3 advance;
					if (action.GetAdvanceVelocity(advance)) {
						droneContext.position = droneContext.position + advance;
						if (droneContext.position.y < droneFloatHeight) {
							droneContext.position.y = droneFloatHeight;
						}
					}
					action.Update(idle, droneContext);
				}

				Check(!victim.hits.empty(), "Rush が突進して実際に当たる");
				if (!victim.hits.empty()) {
					Check(victim.hits[0].reaction == HitReaction::Stagger,
						"Rush の被弾はよろけ（ダウンではない）");
					Check(victim.hits[0].damage == rush->damage, "技のダメージが渡る");
					Check(victim.hits.size() == 1, "一段なので1回しか当たらない");
				}

				// 判定対象を渡していない機体（これが今回のバグの形）は当たらない
				{
					HitRecorder untouched;
					untouched.position = { 0.0f, playerCenterHeight, 40.0f };

					ActionSystem::Context noTargets = droneContext;
					noTargets.position = { 0.0f, droneFloatHeight, 0.0f };
					noTargets.hittables = nullptr; // SetMeleeTargets を渡し忘れた状態
					noTargets.target = &untouched;

					ActionSystem blind;
					blind.Initialize(droneTable);
					blind.Update(pressMelee, noTargets);

					int blindGuard = 0;
					while (blind.IsBusy() && blindGuard++ < 600) {
						MyMath::Vector3 advance;
						if (blind.GetAdvanceVelocity(advance)) {
							noTargets.position = noTargets.position + advance;
							if (noTargets.position.y < droneFloatHeight) {
								noTargets.position.y = droneFloatHeight;
							}
						}
						blind.Update(idle, noTargets);
					}
					Check(untouched.hits.empty(), "判定対象を渡していなければ当たらない（配線忘れの形）");
				}
			}

			Check(burst->bullet.burstCount == 3, "JSONから連射数が読めている");
			Check(burst->active >= (burst->bullet.burstCount - 1) * burst->bullet.burstInterval,
				"持続が連射を撃ち切る長さある（足りないと後続が黙って消える）");

			// --- 1発目は今までどおり発生フレームちょうど ---
			{
				spawner.shots.clear();
				ActionSystem action;
				action.Initialize(droneTable);

				action.Update(pressShot, context);
				while (action.GetActionFrame() < burst->startup) {
					action.Update(idle, context);
				}
				Check(spawner.shots.size() == 1, "1発目は発生フレームちょうど（連射でも意味が変わらない）");
			}

			// --- 持続の間に burstCount 発ぶん出る ---
			{
				spawner.shots.clear();
				ActionSystem action;
				action.Initialize(droneTable);

				action.Update(pressShot, context);
				for (int i = 0; i < burst->TotalFrames(); ++i) {
					action.Update(idle, context);
				}
				Check(spawner.shots.size() == static_cast<size_t>(burst->bullet.burstCount),
					"技1回で burstCount 発ちょうど出る");
			}

			// --- 間隔が burstInterval フレームぶん空いている ---
			{
				spawner.shots.clear();
				ActionSystem action;
				action.Initialize(droneTable);

				std::vector<int> firedFrames;
				size_t seen = 0;
				action.Update(pressShot, context);
				if (spawner.shots.size() > seen) { firedFrames.push_back(action.GetActionFrame()); seen = spawner.shots.size(); }
				for (int i = 0; i < burst->TotalFrames(); ++i) {
					action.Update(idle, context);
					if (spawner.shots.size() > seen) {
						firedFrames.push_back(action.GetActionFrame());
						seen = spawner.shots.size();
					}
				}

				bool spacingOk = firedFrames.size() == static_cast<size_t>(burst->bullet.burstCount);
				for (size_t i = 1; spacingOk && i < firedFrames.size(); ++i) {
					spacingOk = (firedFrames[i] - firedFrames[i - 1]) == burst->bullet.burstInterval;
				}
				Check(spacingOk, "burstInterval フレーム間隔で並ぶ");
			}

			// --- 弾数は技1回につき1消費（発数ぶん減らない）---
			{
				spawner.shots.clear();
				ActionSystem action;
				action.Initialize(droneTable);

				int before = action.GetAmmo(ActionInput::Shot);
				action.Update(pressShot, context);
				for (int i = 0; i < burst->TotalFrames(); ++i) {
					action.Update(idle, context);
				}
				Check(action.GetAmmo(ActionInput::Shot) == before - 1,
					"連射しても弾数は技1回につき1しか減らない");
			}

			// --- 撃ち切る前に途切れたら残りは出ない ---
			{
				spawner.shots.clear();
				ActionSystem action;
				action.Initialize(droneTable);

				action.Update(pressShot, context);
				// 1発目が出るまで進める
				while (spawner.shots.empty()) {
					action.Update(idle, context);
				}
				Check(spawner.shots.size() == 1, "（前提）1発目だけ出ている");

				// 被弾で技が畳まれる状況を作る
				ActionSystem::Context locked = context;
				locked.isActionLocked = true;
				for (int i = 0; i < 60; ++i) {
					action.Update(idle, locked);
				}
				Check(spawner.shots.size() == 1, "途中で中断されたら残りの連射は出ない");
			}

			// --- 次の技へ撃ち残しが持ち越されない ---
			{
				spawner.shots.clear();
				ActionSystem action;
				action.Initialize(droneTable);

				action.Update(pressShot, context);
				while (spawner.shots.empty()) {
					action.Update(idle, context);
				}

				// 中断して、格闘（弾を撃たない技）を出す
				ActionSystem::Context locked = context;
				locked.isActionLocked = true;
				action.Update(idle, locked);

				size_t afterInterrupt = spawner.shots.size();
				action.Update(pressMelee, context);
				const ActionData* meleeAction = droneTable->Find(ActionInput::Melee);
				if (meleeAction) {
					for (int i = 0; i < meleeAction->TotalFrames() + meleeAction->advance.frames; ++i) {
						action.Update(idle, context);
					}
				}
				Check(spawner.shots.size() == afterInterrupt,
					"中断した射撃の残弾が、次の格闘の持続中に紛れ込まない");
			}
		}
	}

	// ============================================================ 陣営（味方には当たらない）
	//
	// 以前は「敵が殴れる相手」の一覧を別に作って自機だけ入れていました。
	// 一覧で分ける方式は攻撃の種類ごとに配線が要るので、実際に弾のほうは穴が残っていました。
	// ここでは、**同じ一覧を全員に渡しても味方を殴らない**ことを見ます。
	{
		std::printf("\n");

		// --- IsHostile の真理値表 ---
		{
			FixedTarget playerSide;   // Team::Player
			HitRecorder enemySide;    // Team::Enemy
			HitRecorder anotherEnemy;

			Check(IsHostile(&playerSide, &enemySide), "陣営が違えば攻撃できる");
			Check(!IsHostile(&enemySide, &anotherEnemy), "同じ陣営どうしは攻撃できない");
			Check(!IsHostile(&enemySide, &enemySide), "自分自身は攻撃できない");
			Check(!IsHostile(&playerSide, nullptr), "相手がいなければ攻撃できない");
			Check(IsHostile(nullptr, &enemySide), "持ち主不明の攻撃は誰にでも当たる");
		}

		// --- 敵が敵を殴らない（全員入りの一覧を渡しても） ---
		{
			// 殴る側は敵。判定の中に「別の敵」と「自機」を両方置く。
			// 敵は自機へ収束してくるので、この配置は実際の戦闘で普通に起きる
			HitRecorder attackerBody;          // Team::Enemy（殴る本人）
			HitRecorder ally;                  // Team::Enemy（巻き込まれる味方）
			HitRecorder playerVictim;          // Team::Player（本来の標的）
			playerVictim.team = Team::Player;

			// 味方を**標的と同じ位置に重ねて**、判定の中で味方だけが抜けることを見る。
			// 距離は刀身が届く既定の位置（突進を挟まない距離）に合わせてある
			ally.position = playerVictim.position;

			// 味方を先に並べる。ここで弾けなければ、味方に当たって技が終わる
			std::vector<IHittable*> everyone = { &ally, &playerVictim };

			ActionSystem::Context shared = context;
			shared.hittables = &everyone; // **陣営で分けていない。全員入り**
			shared.target = &playerVictim;
			shared.owner = &attackerBody;

			ActionSystem action;
			action.Initialize(table);
			action.Update(pressMelee, shared);

			int guard = 0;
			while (action.IsBusy() && guard++ < 600) {
				MyMath::Vector3 advance;
				if (action.GetAdvanceVelocity(advance)) {
					shared.position = shared.position + advance;
				}
				action.Update(idle, shared);
			}

			Check(ally.hits.empty(), "敵の格闘は味方の敵に当たらない");
			Check(!playerVictim.hits.empty(), "同じ一覧に入っている自機にはちゃんと当たる");
			Check(playerVictim.hits.size() == 1, "味方を弾いても1段1ヒットの数は変わらない");
		}
	}

	// ============================================================ 押しっぱなし撃ち（Glaze のマシンガン）
	//
	// ここで捕まえたいのは、実機だと数えるのが難しい壊れ方です:
	//   - 押しても伸びない／離しても止まらない
	//   - 弾倉が空になっても撃ち続ける
	//   - 1発ごとによろけを取ってハメになる
	{
		const ActionTable* glazeTable = ActionTable::Acquire("Glaze");
		const ActionData* mg = glazeTable->Find(ActionInput::Shot);
		if (!mg) {
			Check(false, "Glaze の射撃が技表に無い");
		} else {
			std::printf("\nloaded: %s startup=%d active=%d holdFrames=%d interval=%d ammo=%d perBullet=%d\n\n",
				mg->name.c_str(), mg->startup, mg->active, mg->bullet.holdFrames,
				mg->bullet.burstInterval, mg->ammoMax, mg->ammoPerBullet ? 1 : 0);

			Check(mg->bullet.holdFrames > 0, "押しっぱなし撃ちの指定がある");
			Check(mg->bullet.holdFrames > mg->active, "上限は最低保証より長い（押せば伸びる）");
			Check(mg->ammoPerBullet, "1発ごとに弾倉を食う");
			Check(!mg->causesStagger, "のけぞらせない（1発ごとによろけを取らない）");
			Check(mg->GetReaction() == HitReaction::None, "被弾反応は None に畳まれる");

			// 押した長さごとの発数を数える小物。
			// holdFrames を過ぎても押し続け、いつ打ち切られるかまで見る
			auto CountShots = [&](int holdUntilFrame) {
				RecordingSpawner mgSpawner;
				FixedTarget mgTarget;

				ActionSystem::Context mgContext;
				mgContext.bullets = &mgSpawner;
				mgContext.target = &mgTarget;
				mgContext.isRedLock = true;
				mgContext.position = { 0.0f, 0.0f, 0.0f };
				mgContext.facingYaw = 0.0f;

				InputCommand hold;
				hold.shot = true;
				hold.shotTrigger = true;

				InputCommand keep;
				keep.shot = true; // 押しっぱなし（トリガーは立てない）

				ActionSystem mgAction;
				mgAction.Initialize(glazeTable);
				mgAction.Update(hold, mgContext);

				int frame = 1;
				int guard = 0;
				while (mgAction.IsBusy() && guard++ < 600) {
					++frame;
					mgAction.Update(frame <= holdUntilFrame ? keep : idle, mgContext);
				}
				return mgSpawner.shots.size();
			};

			// 単発（すぐ離す）。active が最低保証なので、1発では終わらない
			const size_t tapShots = CountShots(1);
			// フルに押し続ける。holdFrames で打ち切られる
			const size_t heldShots = CountShots(600);

			std::printf("tap -> %d shots / hold -> %d shots\n\n",
				static_cast<int>(tapShots), static_cast<int>(heldShots));

			Check(tapShots >= 1, "単発でも1発は出る");
			Check(heldShots > tapShots, "押し続けたほうが多く出る");

			// 発生フレームで1発、以降 burstInterval おき。持続は active〜holdFrames
			const size_t expectedHeld = static_cast<size_t>(
				1 + (mg->bullet.holdFrames - 1) / mg->bullet.burstInterval);
			Check(heldShots == expectedHeld, "フルバーストの発数が holdFrames と間隔から決まる");

			const size_t expectedTap = static_cast<size_t>(
				1 + (mg->active - 1) / mg->bullet.burstInterval);
			Check(tapShots == expectedTap, "単発の発数は active（最低保証）で決まる");

			// 途中で離したら、そこで止まる（上限まで撃ち切らない）
			const size_t halfShots = CountShots(mg->startup + mg->bullet.holdFrames / 2);
			Check(halfShots > tapShots, "途中まで押せば単発より多い");
			Check(halfShots < heldShots, "途中で離せば上限まで撃たない");

			// 弾倉。撃ち続ければいつか空になり、空になったら押していても止まる
			{
				RecordingSpawner drySpawner;
				FixedTarget dryTarget;

				ActionSystem::Context dryContext;
				dryContext.bullets = &drySpawner;
				dryContext.target = &dryTarget;
				dryContext.isRedLock = true;

				InputCommand hold;
				hold.shot = true;
				hold.shotTrigger = true;

				ActionSystem dryAction;
				dryAction.Initialize(glazeTable);

				// ボタンを押しっぱなしにしたまま、技が終わるたびに撃ち直す
				int guard = 0;
				while (guard++ < 3000 && dryAction.GetAmmo(ActionInput::Shot) > 0) {
					dryAction.Update(hold, dryContext);
				}

				std::printf("magazine : %d shots fired from %d rounds\n\n",
					static_cast<int>(drySpawner.shots.size()), mg->ammoMax);

				Check(dryAction.GetAmmo(ActionInput::Shot) == 0, "撃ち続ければ弾倉が空になる");
				// 1発1消費なので、出た弾数は弾倉の数を超えない
				Check(drySpawner.shots.size() <= static_cast<size_t>(mg->ammoMax),
					"弾倉の数より多く撃てない（1発ごとに減っている）");

				// 空のまま押し続けても増えない
				const size_t afterEmpty = drySpawner.shots.size();
				for (int i = 0; i < 120; ++i) {
					dryAction.Update(hold, dryContext);
				}
				Check(drySpawner.shots.size() == afterEmpty,
					"弾倉が空なら押し続けても出ない（リロードで1発戻るたびに再開しない）");
			}
		}
	}

	// ============================================================ 頭部バルカン（サブ射撃）
	//
	// 「手に持った銃とは別のボーンから」「左右交互に」「相手を狙わず向いているほうへ」
	// の3つが同時に成立していないと、この武装は成立しません。
	{
		const ActionData* vulcan = table->Find(ActionInput::Sub);
		if (!vulcan) {
			Check(false, "OO_Frame のサブ射撃が技表に無い");
		} else {
			std::printf("\nloaded: %s startup=%d active=%d holdFrames=%d interval=%d joint=\"%s\"\n\n",
				vulcan->name.c_str(), vulcan->startup, vulcan->active,
				vulcan->bullet.holdFrames, vulcan->bullet.burstInterval,
				vulcan->bullet.muzzleJoint.c_str());

			Check(vulcan->bullet.muzzleJoint == "head", "頭から撃つ（技表の既定 R_hand ではない）");
			Check(vulcan->bullet.mirrorMuzzle, "左右の砲門から交互に撃つ");
			Check(vulcan->bullet.aimAlongUpperBody, "狙い先ではなく上半身の向きへ撃つ");
			Check(!vulcan->faceTarget, "振り向き撃ちを持たない");
			// 腕で狙わせると、下ろしたままの腕が最大100度ねじれて肩から下が曲がる
			Check(!vulcan->aimWithArm, "腕で狙わない（頭で撃つ武装なので）");
			Check(vulcan->upperBody, "上半身のモーションは使う（腕の話とは別）");
			// 軽い引き寄せは構いませんが、追尾と呼べる強さにすると
			// 「向いているほうにしか当たらない」という弱点が消えます（自機のビームは0.045）
			Check(vulcan->bullet.homing < 0.02f,
				"誘導は弱いまま（強くすると撒く武装の性格が消える）");
			Check(!vulcan->causesStagger, "刻む武装なのでのけぞらせない");
			Check(vulcan->bullet.holdFrames > 0, "押しっぱなしで撃ち続けられる");

			// 頭と手を別の場所に置く。手から出ていたらここで落ちる
			FakeJoints joints;
			joints.Add("head", 0.0f, 20.0f, 0.0f);
			joints.Add("R_hand", 500.0f, 0.0f, 0.0f);

			InputCommand holdSub;
			holdSub.sub = true;
			holdSub.subTrigger = true;
			InputCommand keepSub;
			keepSub.sub = true;

			RecordingSpawner vulcanSpawner;
			ActionSystem::Context vulcanContext = context;
			vulcanContext.bullets = &vulcanSpawner;
			vulcanContext.joints = &joints;
			// 上半身は真横（+X）を向いている。狙い先（+Z の彼方）とはまったく別の方向
			vulcanContext.upperBodyForward = { 1.0f, 0.0f, 0.0f };

			ActionSystem action;
			action.Initialize(table);
			action.Update(holdSub, vulcanContext);

			int guard = 0;
			while (action.IsBusy() && guard++ < 600) {
				action.Update(keepSub, vulcanContext);
			}

			Check(vulcanSpawner.shots.size() > 1, "押し続けると複数発出る");

			// --- 出どころ ---
			bool allFromHead = true;
			for (const FireRequest& fired : vulcanSpawner.shots) {
				// head は y=20 に置いた。R_hand(x=500) から出ていたら遠く外れる
				if (std::fabs(fired.position.y - (20.0f + vulcan->bullet.muzzleOffset.y)) > 0.001f) {
					allFromHead = false;
					break;
				}
			}
			Check(allFromHead, "全弾が頭のボーンから出る");

			// --- 左右交互 ---
			bool sawLeft = false;
			bool sawRight = false;
			for (const FireRequest& fired : vulcanSpawner.shots) {
				if (fired.position.x > 0.001f) { sawRight = true; }
				if (fired.position.x < -0.001f) { sawLeft = true; }
			}
			Check(sawLeft && sawRight, "左右どちらの砲門からも出ている");
			Check(std::fabs(vulcanSpawner.shots[0].position.x
				+ vulcanSpawner.shots[1].position.x) < 0.001f,
				"隣り合う2発はちょうど左右対称の位置から出る");

			// --- 向き ---
			bool allForward = true;
			for (const FireRequest& fired : vulcanSpawner.shots) {
				if (std::fabs(fired.direction.x - 1.0f) > 0.001f) {
					allForward = false;
					break;
				}
			}
			Check(allForward, "上半身の向き（真横）へ飛ぶ。狙い先へは曲がらない");
			Check(vulcanSpawner.shots[0].spec.homing == vulcan->bullet.homing,
				"技表の誘導がそのまま弾へ渡る");

			// メイン射撃は今までどおり相手を狙う。バルカンの都合を巻き込んでいないか
			{
				RecordingSpawner mainSpawner;
				ActionSystem::Context mainContext = vulcanContext;
				mainContext.bullets = &mainSpawner;

				ActionSystem mainAction;
				mainAction.Initialize(table);
				mainAction.Update(pressShot, mainContext);
				while (mainAction.GetPhase() == ActionSystem::Phase::Startup) {
					mainAction.Update(idle, mainContext);
				}
				Check(mainSpawner.shots.size() == 1, "（前提）メイン射撃も撃てている");
				Check(std::fabs(mainSpawner.shots.back().position.x - 500.0f) < 1.0f,
					"メイン射撃は手のボーンから出る");

				// 銃口から相手の中心へ向いているか。上半身が向いている +X とは
				// まったく別の方向（手を x=500 に置いたので、相手へは -X 側）
				const FireRequest& fired = mainSpawner.shots.back();
				MyMath::Vector3 expected =
					MyMath::Normalize(target.GetCenterPosition() - fired.position);
				const float alignment = MyMath::Dot(fired.direction, expected);
				Check(alignment > 0.999f, "メイン射撃は今までどおり相手の中心を狙う");
				Check(fired.direction.x < 0.0f, "上半身の向き（+X）には引きずられない");
			}
		}
	}

	// ============================================================ 敵版 OO_Frame の技表
	//
	// 以前は自機の技表を借りていました。分けた以上、
	// 「別の実体になっているか」と「敵が使えないデータを持っていないか」を見ます。
	{
		const ActionTable* enemyTable = ActionTable::Acquire("OO_Frame_Enemy");

		Check(enemyTable != table, "自機とは別の技表になっている");

		// AIController が出せるのは Shot と Melee だけ。サブを載せても一生撃たれない
		Check(enemyTable->Find(ActionInput::Sub) == nullptr,
			"敵版はサブ射撃を持たない（AIが出せないので載せていない）");
		Check(table->Find(ActionInput::Sub) != nullptr,
			"自機のほうは持っている（巻き添えで消していない）");

		// 3段格闘は敵も使う。派生が繋がっているか
		const ActionData* enemyN1 = nullptr;
		for (size_t i = 0; i < enemyTable->GetCount(); ++i) {
			if (enemyTable->Get(i).name == "MeleeN1") { enemyN1 = &enemyTable->Get(i); }
		}
		Check(enemyN1 != nullptr, "敵版も格闘1段目を持つ");
		if (enemyN1) {
			Check(enemyN1->next == "MeleeN2", "2段目へ繋がっている");
			Check(enemyTable->IndexOfName("MeleeN2") >= 0, "2段目が実在する");
			Check(enemyTable->IndexOfName("MeleeN3") >= 0, "3段目が実在する");
		}

		// 存在しない技名をキャンセル先に書くと読み込み時に警告が出る。
		// 自機からコピーしたときに Vulcan を消し忘れる、がいちばん起きやすい
		for (size_t i = 0; i < enemyTable->GetCount(); ++i) {
			const ActionData& action = enemyTable->Get(i);
			bool allResolve = true;
			for (const std::string& name : action.cancelActions) {
				if (enemyTable->IndexOfName(name) < 0) { allResolve = false; }
			}
			Check(allResolve, "キャンセル先の技名が全部この表の中にある");
		}

		// 分けた時点では数値を変えていない。ここが割れたのは「意図して敵を調整した」とき
		const ActionData* enemyShot = enemyTable->Find(ActionInput::Shot);
		Check(enemyShot && shot && enemyShot->damage == shot->damage,
			"分離した時点では威力は自機と同じ（挙動を変えていない）");
	}

	// ============================================================ のけぞらない被弾
	{
		const ActionData* beam = table->Find(ActionInput::Shot);   // OO_Frame のメイン射撃
		const ActionData* n3 = byName("MeleeN3");

		// 手に持った銃の技は今までどおり腕で狙う。既定を変えていないか
		Check(beam && beam->aimWithArm, "メイン射撃は腕で狙う（既定のまま）");
		Check(byName("MeleeN1") && byName("MeleeN1")->aimWithArm,
			"指定の無い技の既定は true（既存のJSONの意味が変わっていない）");

		Check(beam && beam->GetReaction() == HitReaction::Stagger,
			"既定はよろけ（既存の技の意味が変わっていない）");
		Check(n3 && n3->GetReaction() == HitReaction::Down,
			"ダウン指定はダウンのまま");

		// 刻む武装は全部のけぞらせない。1波目は Mark.09 が3体なので、
		// 3点バースト x 3体でよろけに入り直し続けて動けなくなる
		const ActionTable* droneTable = ActionTable::Acquire("Mark.09");
		const ActionData* burstShot = droneTable->Find(ActionInput::Shot);
		Check(burstShot && burstShot->GetReaction() == HitReaction::None,
			"Mark.09 の3点バーストはのけぞらせない");
		Check(burstShot && burstShot->downValue > 0.0f,
			"のけぞらせなくてもダウン値は溜まる（当て続ければ転ぶ）");

		// 格闘まで一緒に消さない。突進して斬る技はよろけて当然
		const ActionData* rushAction = droneTable->Find(ActionInput::Melee);
		Check(rushAction && rushAction->GetReaction() == HitReaction::Stagger,
			"Mark.09 の格闘はよろけたまま");

		// causesDown のほうが強い。両方書いてあってもダウンになる
		ActionData both;
		both.causesDown = true;
		both.causesStagger = false;
		Check(both.GetReaction() == HitReaction::Down, "causesDown は causesStagger より強い");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
