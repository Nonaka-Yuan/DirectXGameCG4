#pragma once
#include "EwanScript.h"

/// <summary>
/// 決めた相手（target）の x に合わせて横へ動く（y と z と向きはそのまま）。どこまで進んでも下に敷いてある、大きな背景（海の水面など）に付ける。
/// </summary>
/// <remarks>
/// 見た目だけ。当たりは持たせない。相手が動いた後に合わせるのは次の更新なので 1 フレーム遅れるが、一色の大きな板なので見えない。
/// </remarks>
class FollowX : public Behaviour {
	EW_SCRIPT(FollowX);

public:
	/// <summary>x を合わせる相手の名前</summary>
	EW_FIELD(std::string, target, "player");

	void Update() override;
};
