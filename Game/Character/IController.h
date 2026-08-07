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

	/// <summary>
	/// ジャンプの2度押し判定を行うかどうかを切り替えます。
	/// </summary>
	/// <param name="enabled">false にすると、押した瞬間にそのまま jumpTrigger を出します</param>
	/// <remarks>
	/// 2度押しでブーストが出ない状況（すでにブースト中など）では、単押しか判定するための
	/// 猶予を待つ意味がありません。そういう状態を知っているのは Character 側なので、
	/// ここから指示を降ろす形にしています。実装しないコントローラは常に判定ありのままです。
	/// </remarks>
	virtual void SetJumpDoubleTapEnabled(bool /*enabled*/) {}
};
