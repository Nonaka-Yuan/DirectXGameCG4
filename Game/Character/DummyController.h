#pragma once
#include "IController.h"

/// <summary>
/// ロックオンとカメラの確認用に置く「的」のコントローラ。
/// </summary>
/// <remarks>
/// 左右にゆっくり往復するだけで、判断は一切しません。
/// M4で AIController（距離帯による行動抽選 + AIDirector のトークン制）に差し替える前提の
/// 使い捨て実装です。ここに戦闘ロジックを足さないでください。
/// </remarks>
class DummyController : public IController {
public:
	/// <param name="strafe">true で左右に往復、false でその場に立ち続ける</param>
	/// <param name="phaseOffsetFrames">複数体が同じ動きにならないようにずらす量</param>
	void Initialize(bool strafe = true, int phaseOffsetFrames = 0);

	void Update() override;

	const InputCommand& GetCommand() const override { return command_; }

private:
	InputCommand command_;
	int frame_ = 0;
	bool strafe_ = true;

	/// <summary>往復の片道フレーム数</summary>
	static constexpr int kHalfCycleFrames = 120;
};
