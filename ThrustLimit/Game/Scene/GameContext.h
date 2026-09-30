#pragma once
#include "BattleWorld.h"
#include "SceneLayout.h"
#include "SceneUiKit.h"
#include "TitleStage.h"
#include <cstdint>

/// <summary>
/// シーンをまたいで生き続けるもの。ゲームが1つ持ち、各シーンにはコンストラクタで参照を渡します。
/// </summary>
/// <remarks>
/// **置くのは「作り直すと重いもの」と「画面をまたいで覚えておくもの」だけ**です。
/// 軽いもの・その画面だけのものは、シーンのメンバに持たせてください（シーンは入るたびに作り直されます）。
/// </remarks>
struct GameContext {
	/// <summary>
	/// 戦場。**1度だけ組み立て、アプリが終わるまで生かします。**
	/// </summary>
	/// <remarks>作り直すと、やり直しのたびに `.glb` の読み込みとGPU確保が走ります。遊び直しは `Reset` です。</remarks>
	BattleWorld world;

	SceneLayout layout;

	/// <summary>タイトルの背景。`.glb` を読むので、タイトルに戻るたびに読み直さないようここに置く</summary>
	TitleStage titleStage;

	SceneUiKit ui;

	/// <summary>やり直しのたびに種を進める。同じ配置の繰り返しを避けるため</summary>
	uint32_t NextWaveSeed() { return ++waveSeed; }
	uint32_t waveSeed = 20260826u;

	static constexpr const char* kLayoutPath = "resources/Scene/layout.json";

	/// <summary>
	/// ポーズ中のBGMの音量倍率。
	/// </summary>
	/// <remarks>**止めずに下げます。** 止めると、ポーズを開け閉めするたびに曲が頭へ戻ります。</remarks>
	static constexpr float kPausedBgmScale = 0.35f;
};
