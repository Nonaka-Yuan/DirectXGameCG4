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

	/// <summary>
	/// ゲームの絵がメインウィンドウのどこに出ているか（クライアント座標のピクセル。ImGui の座標と同じ）。
	/// </summary>
	struct GameViewRect {
		float left = 0.0f;
		float top = 0.0f;
		float width = 0.0f;
		float height = 0.0f;
		/// <summary>マウスカーソルが絵の上にあるか（パネルや余白の上なら false）</summary>
		bool isHovered = false;
	};

	/// <summary>
	/// ゲームの絵の場所。マウスで画面の中を指したいとき（エディタなど）に、カーソルの位置を絵の中の位置に直すのに使います。
	/// </summary>
	/// <remarks>
	/// **前のフレームの値です。** Debug では絵は「Game」パネルの中に縮めて出ていて、その配置はゲームの Update の後に決まるためです。
	/// Release ではウィンドウ全体です。
	/// </remarks>
	const GameViewRect& GetGameViewRect();

	/// <summary>
	/// ゲームの絵の上でもマウスカーソルを出したままにするか。既定は false（絵の上では消す）。
	/// </summary>
	/// <remarks>エディタのように、カーソルで指して操作する画面のあいだだけ true にしてください</remarks>
	void SetGameViewCursorVisible(bool visible);
}
