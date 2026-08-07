#pragma once
#include "Bullet.h"
#include "EwanEngine.h"
#include "Game/Action/ActionData.h"
#include <array>
#include <memory>

/// <summary>
/// 弾の固定長プール。
/// </summary>
/// <remarks>
/// 弾は毎フレーム生成・消滅するので、new / delete は一切しません。
/// 空きスロットを線形に探して使い回します。
///
/// 描画は共有の球モデル1つをN回描きます。Model::Draw がトランスフォームを
/// 引数で取るので、弾ごとに頂点バッファを確保する必要はありません。
/// ただし WorldTransform は自前の定数バッファを持つため、こちらはスロットぶん必要です
/// （1つを使い回すと、GPUが読む頃には最後の1発の行列で上書きされていて全弾が重なります）。
/// </remarks>
class BulletManager : public IBulletSpawner {
public:
	void Initialize();

	/// <summary>全弾を消します（ラウンド開始時など）。</summary>
	void Clear();

	/// <summary>
	/// 弾を1発撃ちます。
	/// </summary>
	/// <param name="position">発射位置（ワールド）</param>
	/// <param name="direction">進行方向。正規化されていなくても構いません</param>
	/// <param name="spec">弾のパラメータ</param>
	/// <param name="target">誘導先。nullptr なら直進</param>
	/// <param name="damage">M3で使用</param>
	/// <param name="downValue">M3で使用</param>
	/// <returns>空きが無かった場合は false</returns>
	bool Fire(const MyMath::Vector3& position, const MyMath::Vector3& direction,
		const BulletSpec& spec, const ITargetProvider* target,
		float damage, float downValue) override;

	void Update();
	void Draw(const EwanEngine::Camera& camera);

	void DrawImGui();

	int GetActiveCount() const { return activeCount_; }

private:
	/// <summary>
	/// 同時に存在できる弾数。M4で敵も撃ち始めることを見込んだ枠です。
	/// </summary>
	/// <remarks>
	/// スロットぶん WorldTransform（256バイトの定数バッファ）を確保するので、
	/// 増やすときはそのコストとセットで考えてください。
	/// </remarks>
	static constexpr int kMaxBullets = 64;

	/// <summary>シミュレーション側。描画リソースを一切持ちません</summary>
	std::array<Bullet, kMaxBullets> bullets_{};

	/// <summary>描画側。bullets_ と同じ添字で対応します</summary>
	std::array<EwanEngine::WorldTransform, kMaxBullets> transforms_;

	int activeCount_ = 0;

	/// <summary>全弾で共有する見た目</summary>
	std::unique_ptr<EwanEngine::Model> model_;
};
