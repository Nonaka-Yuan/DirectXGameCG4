#pragma once
#include "EwanEngine.h"
#include <array>
#include <memory>

class Stage;

/// <summary>
/// 次のステージ（ボス部屋）があるステージで、右端の手前に置く「→」の目印。光りながら右へ揺れる。
/// </summary>
/// <remarks>
/// ステージのブロックの箱（resources/block）を細長くして3本（軸と、先の山形の2本）で組む。ライトを当てずに色だけで光らせる。
/// 置き場所はステージから毎フレーム決める（右端から kTilesFromEnd マス手前の列の、いちばん下の床の上）。
/// キャラクターを隠さないよう、少し奥（+Z）に置く。
/// </remarks>
class StageArrow {
public:
	void Initialize();

	/// <summary>置き場所を決めて揺らす。次のステージが無ければ出さない</summary>
	void Update(const Stage& stage);

	/// <summary>Model::PreDraw と PostDraw の間で呼ぶ</summary>
	void Draw(const EwanEngine::Camera& camera);

private:
	/// <summary>軸・上の山・下の山</summary>
	static constexpr int kPartCount = 3;

	std::unique_ptr<EwanEngine::Model> model_;
	uint32_t whiteTexture_ = 0;
	std::array<EwanEngine::WorldTransform, kPartCount> transforms_;
	EwanEngine::ObjectColor color_;
	bool isVisible_ = false;
	int timer_ = 0;
};
