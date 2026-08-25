// 機体ごとの寸法（MachineSpec）の読み込みをゲーム抜きで確かめるハーネス。
//
// JSONのキー名を打ち間違えても、読み込みは黙って既定値を残すだけで何も言いません。
// 「浮かせたはずなのに浮かない」「向くはずなのに向かない」がここで捕まります。
#include "Game/Character/MachineSpec.h"
#include <cmath>
#include <cstdio>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

static bool Near(float a, float b, float tolerance = 0.001f) {
	return std::fabs(a - b) <= tolerance;
}

int main() {
	// --- 1. JSONが無い機体でも実体が返る（既定値） ---
	{
		const MachineSpec* unknown = MachineTable::Acquire("__no_such_model_for_test__");
		Check(unknown != nullptr, "JSONが無くても nullptr は返さない");
		if (unknown) {
			// 既定値は OO_Frame の値。地上機ならJSONを置かなくても動く
			Check(Near(unknown->centerHeight, 5.0f), "既定の centerHeight は 5.0");
			Check(Near(unknown->hitRadius, 3.0f), "既定の hitRadius は 3.0");
			Check(Near(unknown->floatHeight, 0.0f), "既定は地上機（floatHeight 0）");
			Check(Near(unknown->modelOffsetY, 0.0f), "既定は原点補正なし");
			Check(Near(unknown->explosionScale, 1.0f), "既定の爆発の大きさは 1.0");
			Check(!unknown->faceAimWhileActing, "既定は上半身で狙う（機体ごと向かない）");
		}
	}

	// --- 2. 同じ機体名は同じ実体を返す（キャッシュ） ---
	{
		const MachineSpec* first = MachineTable::Acquire("OO_Frame");
		const MachineSpec* second = MachineTable::Acquire("OO_Frame");
		Check(first == second, "2回目以降はキャッシュから同じ実体が返る");
	}

	// --- 3. OO_Frame（地上機） ---
	{
		const MachineSpec* spec = MachineTable::Acquire("OO_Frame");
		std::printf("\nOO_Frame : center %.2f  hit %.2f  float %.2f  offset %.2f  hp %.0f  thruster \"%s\"\n\n",
			spec->centerHeight, spec->hitRadius, spec->floatHeight,
			spec->modelOffsetY, spec->maxHp, spec->thrusterJoint.c_str());

		Check(Near(spec->floatHeight, 0.0f), "OO_Frame は地上機");
		Check(Near(spec->modelOffsetY, 0.0f), "OO_Frame の原点は底面にある（補正0）");
		Check(!spec->thrusterJoint.empty(), "OO_Frame はバーニアのボーンを指している");
		Check(!spec->faceAimWhileActing, "OO_Frame は上半身で狙う（機体は進行方向を向く）");
		Check(spec->maxHp > 0.0f, "耐久が入っている");
		Check(Near(spec->explosionScale, 1.0f), "OO_Frame の爆発が大きさの基準（1.0）");
	}

	// --- 4. Mark.09（浮遊機体） ---
	{
		const MachineSpec* spec = MachineTable::Acquire("Mark.09");
		std::printf("\nMark.09  : center %.2f  hit %.2f  float %.2f  offset %.2f  hp %.0f  faceAim %d  thruster \"%s\"\n\n",
			spec->centerHeight, spec->hitRadius, spec->floatHeight, spec->modelOffsetY,
			spec->maxHp, spec->faceAimWhileActing ? 1 : 0, spec->thrusterJoint.c_str());
		std::printf("           explosionScale %.2f\n\n", spec->explosionScale);

		// ここが既定値のままなら、JSONが読めていないかキー名を間違えている
		Check(spec->floatHeight > 0.0f, "浮遊している（floatHeight が0でない）");
		Check(spec->faceAimWhileActing, "技のあいだ機体ごと狙い先を向く設定になっている");
		Check(spec->thrusterJoint.empty(), "バーニアを持たない（噴射を付けない）");
		// 実数で縛らない。調整のたびにテストが落ちると、直すのがテストの側になります。
		// ここで見たいのは「JSONが読めているか」だけ。620 は MachineSpec の組み込み既定値で、
		// 自機の現在値とは別物です（自機を620にしたらこの検査は無意味になります）
		Check(!Near(spec->maxHp, 620.0f), "耐久がJSONから読めている（既定値のままではない）");
		// 自機の値は調整で動くので、literal ではなく実際に引いて比べる
		Check(spec->maxHp < MachineTable::Acquire("OO_Frame")->maxHp, "自機より柔らかい");
		Check(spec->explosionScale > 0.0f && spec->explosionScale < 1.0f,
			"爆発は自機より小さい（全高の比。既定値の1.0のままなら読めていない）");

		// 原点が底面にあるモデルなので補正は不要。
		// ここが0でないなら、モデルを直したのにJSONを戻し忘れている
		Check(Near(spec->modelOffsetY, 0.0f), "原点補正は不要（モデルの原点が底面にある）");

		// マーカーは機体の底面からの高さで置く。浮遊高度を足し込んでいたら大きすぎる値になる
		Check(spec->centerHeight > 0.0f && spec->centerHeight < spec->floatHeight,
			"centerHeight は底面からの高さ（浮遊高度を足し込んでいない）");
		Check(spec->hitRadius > 0.0f && spec->hitRadius < 3.0f, "当たり判定は自機より小さい");
	}

	// --- 5. テーブルの参照キー（actions / effects） ---
	//
	// 「同じ技でモデルだけ違う」機体が、元の機体の技表を借りられるかを見ます。
	// ここが機体IDのままだと、色違いの敵のぶんだけフレームデータが複製されます。
	{
		// 指定していない機体は自分のIDに解決される。
		// **空文字のまま返ると ActionTable::Acquire が "resources/actions/.json" を掴みます。**
		// 読み込みは黙って失敗して技が全部消えるので、必ず埋まっていることを確かめます
		const MachineSpec* base = MachineTable::Acquire("OO_Frame");
		Check(base->actions == "OO_Frame", "指定が無ければ actions は機体IDに解決される");
		Check(base->effects == "OO_Frame", "指定が無ければ effects は機体IDに解決される");

		const MachineSpec* mark = MachineTable::Acquire("Mark.09");
		Check(mark->actions == "Mark.09", "Mark.09 も自分の技表を引く");
		Check(mark->effects == "Mark.09", "Mark.09 も自分の設定を引く");

		// JSONが無い機体でも空にはならない
		const MachineSpec* unknown = MachineTable::Acquire("__no_such_model_for_test__");
		Check(!unknown->actions.empty(), "JSONが無くても actions は空にならない");
		Check(!unknown->effects.empty(), "JSONが無くても effects は空にならない");

		// 色違いの敵。モデルは別なのに技表と噴射は自機のものを借りる
		const MachineSpec* variant = MachineTable::Acquire("OO_Frame_Enemy");
		std::printf("\nOO_Frame_Enemy : actions \"%s\"  effects \"%s\"  hp %.0f\n\n",
			variant->actions.c_str(), variant->effects.c_str(), variant->maxHp);

		// 技表は分けました。借りたままだと、自機の手触りを詰めるたびに敵の性能が動きます
		Check(variant->actions == "OO_Frame_Enemy", "色違いの敵は自分の技表を持つ");
		Check(variant->effects == "OO_Frame", "噴射の設定だけは自機のものを借りる");
		Check(variant != base, "寸法は別の実体");
		Check(!Near(variant->maxHp, 620.0f), "耐久は自分の値（既定値のままではない）");
		Check(variant->maxHp < base->maxHp, "自機より柔らかい");
		Check(!variant->thrusterJoint.empty(), "自機と同じリグなのでバーニアのボーンを持つ");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed == 0 ? 0 : 1;
}
