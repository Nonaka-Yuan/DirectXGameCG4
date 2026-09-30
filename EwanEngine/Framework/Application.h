#pragma once
#include "IGame.h"

namespace EwanEngine {

	/// <summary>
	/// エンジンを起動して、ゲームを回します。ウィンドウが閉じられるか、ゲームが終了を求めたら戻ります。
	/// </summary>
	/// <remarks>
	/// ゲームの `main` はこれを呼ぶだけです。
	/// ```cpp
	/// return EwanEngine::Run([] { return std::make_unique<MyGame>(); });
	/// ```
	/// 作り方（factory）を受け取るのは、起動中にゲームを作り直せるようにするためです。
	/// </remarks>
	int Run(const GameFactory& factory);

	/// <summary>
	/// 今のゲームを片付けて、作り直します。次のフレームの頭で行います。
	/// </summary>
	/// <remarks>
	/// **片付け漏れの確認用です。** 「Engine」パネルのSRV枠やテクスチャの数が、作り直した後に元へ戻れば漏れていません。
	/// </remarks>
	void RequestRestartGame();
}
