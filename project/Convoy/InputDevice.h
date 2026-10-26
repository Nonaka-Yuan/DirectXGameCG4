#pragma once

/// <summary>
/// 最後に触ったのがキーボードかパッドか。操作の案内（タイトルの「決定」・ゲーム中の右上）の表記を切り替えるのに使う。
/// </summary>
/// <remarks>
/// ゲームが毎フレーム Update を1回呼ぶ（ConvoyGame::Update）。シーンをまたいでも覚えている。
/// キーが押されたらキーボード、パッドのボタンが押されたかスティックを倒したらパッド。
/// 始めはパッドがつながっていればパッド。
/// </remarks>
namespace InputDevice {
	void Update();

	bool IsUsingPad();
}
