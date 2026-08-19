// アニメーションのクリップ選択と再生モードの検証。
// Animator は描画に依存しないのでゲーム抜きで回せる。
#include "Animation/Animator.h"
#include <cmath>
#include <cstdio>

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

	Animatior::Finalize();

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
