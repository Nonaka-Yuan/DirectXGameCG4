#pragma once
#include "InputCommand.h"

/// <summary>
/// 機体を操作するものの共通インターフェース。
/// </summary>
/// <remarks>
/// 実装は PlayerController（人間）と AIController（CPU、M4で追加予定）の2種類。
/// どちらも InputCommand を出力するだけで、Character の座標を直接いじってはいけません。
/// </remarks>
class IController {
public:
	virtual ~IController() = default;

	/// <summary>
	/// 1フレーム分の入力を生成します。Character::Update から呼ばれます。
	/// </summary>
	virtual void Update() = 0;

	/// <summary>
	/// 生成済みのコマンドを取得します。
	/// </summary>
	virtual const InputCommand& GetCommand() const = 0;
};
