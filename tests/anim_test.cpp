// アニメーションのクリップ選択と再生モードの検証。
// Animator は描画に依存しないのでゲーム抜きで回せる。
#include "Animation/Animator.h"
#include "Animation/Skeleton.h"
#include <cmath>
#include <cstdio>
#include <iterator>

using namespace EwanEngine;

static int g_failed = 0;

// 検証に使う機体。差し替えたら GameScene.h の kMobileSuitModelName と合わせること
static const char* kModelDir = "resources/OO_Frame";
static const char* kModelFile = "OO_Frame.glb";

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

/// Model::Update の時間進行と同じ規則をここで再現する
static float Advance(float time, float duration, bool loop, bool& finished) {
	time += 1.0f / 60.0f;
	if (loop) {
		if (duration > 0.0f) {
			time = std::fmod(time, duration);
		} else {
			time = 0.0f;
		}
	} else if (time >= duration) {
		time = duration;
		finished = true;
	}
	return time;
}

int main() {
	// 素材が置かれていないと以降の検証が全部意味を失う。
	// nullptr のまま先へ進むと落ちるので、失敗として報告して抜ける
	if (Animatior::Acquire(kModelDir, kModelFile) == nullptr) {
		Check(false, "model file not found (see kModelDir/kModelFile)");
		return 1;
	}

	// --- 手持ちの素材に何が入っているかを出す ---
	const char* files[][2] = {
		{ kModelDir, kModelFile },
		{ "resources/Glaze",  "Glaze.glb" },
		{ "resources/OO",     "OO.glb" },
	};

	for (const auto& file : files) {
		const AnimationSet& set = Animatior::AcquireSet(file[0], file[1]);
		std::printf("%s/%s : %zu clip(s)\n", file[0], file[1], set.size());
		for (const auto& entry : set) {
			std::printf("    \"%s\"  %.3f sec  (%zu nodes)\n",
				entry.first.c_str(), entry.second.duration, entry.second.nodeAnimations.size());
		}
	}
	std::printf("\n");

	// --- 1. 名前を省略すると先頭のクリップが返る ---
	{
		const Animation* first = Animatior::Acquire(kModelDir, kModelFile);
		Check(first != nullptr, "名前を省略しても取得できる");
		Check(first && first->duration > 0.0f, "尺が読めている");
		Check(first && !first->nodeAnimations.empty(), "ボーンのキー列が入っている");
	}

	// --- 2. 名前を指定して取れる ---
	{
		const AnimationSet& set = Animatior::AcquireSet(kModelDir, kModelFile);
		const std::string& name = set.begin()->first;

		const Animation* byName = Animatior::Acquire(kModelDir, kModelFile, name);
		Check(byName == &set.begin()->second, "クリップ名で同じ実体が引ける");
	}

	// --- 3. 無い名前を指定したら nullptr（呼び出し側が今の再生を続けられる） ---
	{
		const Animation* missing = Animatior::Acquire(kModelDir, kModelFile, "__no_such_clip__");
		Check(missing == nullptr, "存在しないクリップ名は nullptr が返る");
	}

	// --- 3b. 壊れた入力でも落ちない ---
	{
		// クリップが入っていない.glb（OO.glb がまさにこれ）
		const AnimationSet& noClips = Animatior::AcquireSet("resources/OO", "OO.glb");
		Check(noClips.empty(), "クリップが無いファイルは空で返る（落ちない）");
		Check(Animatior::Acquire("resources/OO", "OO.glb") == nullptr, "空ファイルからの取得は nullptr");

		// そもそも存在しないファイル
		const AnimationSet& missingFile = Animatior::AcquireSet("resources/__nowhere__", "__nothing__.glb");
		Check(missingFile.empty(), "存在しないファイルも空で返る（落ちない）");
	}

	// --- 4. 同じファイルは一度しかパースされない ---
	{
		const AnimationSet& a = Animatior::AcquireSet(kModelDir, kModelFile);
		const AnimationSet& b = Animatior::AcquireSet(kModelDir, kModelFile);
		Check(&a == &b, "2回目以降はキャッシュから同じ実体が返る");
	}

	// --- 5. ループ再生は尺を超えたら頭へ戻る ---
	{
		const Animation* clip = Animatior::Acquire(kModelDir, kModelFile);
		float time = 0.0f;
		bool finished = false;

		int frames = static_cast<int>(clip->duration * 60.0f) + 30;
		for (int i = 0; i < frames; ++i) {
			time = Advance(time, clip->duration, true, finished);
		}
		Check(time < clip->duration, "ループ再生は尺の中に収まり続ける");
		Check(!finished, "ループ再生では終了フラグが立たない");
	}

	// --- 6. Once 再生は末尾で止まる ---
	{
		const Animation* clip = Animatior::Acquire(kModelDir, kModelFile);
		float time = 0.0f;
		bool finished = false;

		int frames = static_cast<int>(clip->duration * 60.0f) + 1;
		for (int i = 0; i < frames; ++i) {
			time = Advance(time, clip->duration, false, finished);
		}
		Check(finished, "Once 再生は末尾で終了フラグが立つ");
		Check(std::fabs(time - clip->duration) < 0.0001f, "末尾で時間が止まる");

		// さらに回しても頭へ戻らない
		for (int i = 0; i < 120; ++i) {
			time = Advance(time, clip->duration, false, finished);
		}
		Check(std::fabs(time - clip->duration) < 0.0001f, "そのまま最後の姿勢を保持し続ける");
	}

	// --- 7. 姿勢が時間で実際に変化すること（末尾で止める処理に意味があるかの確認） ---
	{
		const Animation* clip = Animatior::Acquire(kModelDir, kModelFile);

		// ボーンの多くは回転しか持たないので、全ノードを走査してどれかが動いていれば良しとする
		int movingNodes = 0;
		for (const auto& entry : clip->nodeAnimations) {
			const NodeAnimation& node = entry.second;

			MyMath::Quaternion rotStart = Animatior::CalculateValue(node.rotate.keyframes, 0.0f);
			MyMath::Quaternion rotMid = Animatior::CalculateValue(node.rotate.keyframes, clip->duration * 0.5f);
			bool rotates = std::fabs(rotMid.x - rotStart.x) > 0.0001f
				|| std::fabs(rotMid.y - rotStart.y) > 0.0001f
				|| std::fabs(rotMid.z - rotStart.z) > 0.0001f
				|| std::fabs(rotMid.w - rotStart.w) > 0.0001f;

			MyMath::Vector3 posStart = Animatior::CalculateValue(node.translate.keyframes, 0.0f);
			MyMath::Vector3 posMid = Animatior::CalculateValue(node.translate.keyframes, clip->duration * 0.5f);
			bool translates = std::fabs(posMid.x - posStart.x) > 0.0001f
				|| std::fabs(posMid.y - posStart.y) > 0.0001f
				|| std::fabs(posMid.z - posStart.z) > 0.0001f;

			if (rotates || translates) {
				++movingNodes;
			}
		}
		std::printf("       (%d / %zu nodes animate)\n", movingNodes, clip->nodeAnimations.size());
		Check(movingNodes > 0, "時間を進めると姿勢が変化する（キー列が実際に動いている）");
	}

	// --- 機体が「状態→クリップ」の対応表ぶんを全部持っているか ---
	//
	// **無いクリップは黙って据え置かれます**（Character::HasClip が弾く）。
	// エラーも警告も出ないまま、その状態のときだけモーションが止まるので、
	// 実機で気づくのがいちばん難しい壊れ方です。書き出し漏れをここで捕まえます。
	{
		// docs/BlenderExport.md §5 の対応表。名前を変えるときは両方直すこと
		const char* required[] = {
			"Idle", "Run", "Boost", "BoostDash", "Fall", "Landing", "Overheat",
			"Stagger", "Down", "StandUp",
			"Step_F", "Step_B", "Step_L", "Step_R",
			"MainShot", "MeleeN1", "MeleeN2", "MeleeN3", "MeleeRush",
		};

		// 3段格闘と押しっぱなし射撃を持つ機体。技表のフレーム数と尺が噛み合っている必要がある
		const char* rigged[][2] = {
			{ kModelDir, kModelFile },
			{ "resources/Glaze", "Glaze.glb" },
		};

		for (const auto& model : rigged) {
			const AnimationSet& set = Animatior::AcquireSet(model[0], model[1]);
			if (set.empty()) {
				Check(false, "クリップが1つも読めない機体がある");
				continue;
			}

			int missing = 0;
			for (const char* name : required) {
				if (Animatior::Acquire(model[0], model[1], name) == nullptr) {
					std::printf("    ! %s/%s に \"%s\" がありません\n", model[0], model[1], name);
					++missing;
				}
			}
			std::printf("%s/%s : 対応表 %d 件中 %d 件不足\n",
				model[0], model[1], static_cast<int>(std::size(required)), missing);
			Check(missing == 0, "状態→クリップの対応表ぶんが全部そろっている");
		}
	}
	Animatior::Finalize();


	// --- 8. 上半身レイヤー: 指定した部分木だけが差し替わる ---
	{
		// root -> waist -> body -> head と、waist -> leg の小さな骨格を手で組む。
		// このリグと同じ形（脚は waist の子、胸から上は body の子）にしてある
		Skeleton skeleton;
		const char* names[] = { "root", "waist", "body", "head", "leg" };
		for (int32_t i = 0; i < 5; ++i) {
			Joint joint;
			joint.name = names[i];
			joint.index = i;
			joint.transform.scale = { 1.0f, 1.0f, 1.0f };
			joint.transform.rotate = { 0.0f, 0.0f, 0.0f, 1.0f };
			joint.transform.translate = { 0.0f, 0.0f, 0.0f };
			skeleton.joints.push_back(joint);
			skeleton.jointMap[joint.name] = i;
		}
		skeleton.root = 0;
		skeleton.joints[0].children = { 1 };          // root -> waist
		skeleton.joints[1].children = { 2, 4 };       // waist -> body, leg
		skeleton.joints[2].children = { 3 };          // body -> head
		skeleton.joints[1].parent = 0;
		skeleton.joints[2].parent = 1;
		skeleton.joints[3].parent = 2;
		skeleton.joints[4].parent = 1;

		// 全ボーンに1キーだけ持つクリップを2本作る。値で見分ける
		auto makeClip = [&](float mark) {
			Animation clip;
			clip.duration = 1.0f;
			for (const char* name : names) {
				NodeAnimation node;
				node.translate.keyframes.push_back({ 0.0f, { mark, 0.0f, 0.0f } });
				node.rotate.keyframes.push_back({ 0.0f, { 0.0f, 0.0f, 0.0f, 1.0f } });
				node.scale.keyframes.push_back({ 0.0f, { 1.0f, 1.0f, 1.0f } });
				clip.nodeAnimations[name] = node;
			}
			return clip;
		};
		Animation lower = makeClip(1.0f); // 下半身（走り）のつもり
		Animation upper = makeClip(2.0f); // 上半身（射撃）のつもり

		ApplyAnimation(skeleton, lower, 0.0f);
		ApplyAnimationSubtree(skeleton, upper, 0.0f, "body");

		auto markOf = [&](const char* name) {
			return skeleton.joints[skeleton.jointMap[name]].transform.translate.x;
		};
		Check(markOf("body") == 2.0f, "body は上半身クリップに差し替わる");
		Check(markOf("head") == 2.0f, "body の子（頭）も差し替わる");
		Check(markOf("root") == 1.0f, "root は下半身クリップのまま");
		Check(markOf("waist") == 1.0f, "waist は下半身クリップのまま");
		Check(markOf("leg") == 1.0f, "脚は下半身クリップのまま（waist の子なので巻き込まれない）");

		// 持っていないボーン名を渡しても何も起きない
		ApplyAnimationSubtree(skeleton, lower, 0.0f, "__no_such_joint__");
		Check(markOf("body") == 2.0f, "知らないボーン名なら何も上書きしない");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
