#pragma once
#include "Bullet.h"
#include "EwanEngine.h"
#include "Game/Action/ActionData.h"
#include "Game/Battle/FieldBounds.h"
#include "Game/Effect/SparkEffect.h"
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

	/// <summary>弾を1発撃ちます。空きが無かった場合は false。</summary>
	bool Fire(const FireRequest& request) override;

	/// <summary>
	/// 弾が当たる対象を差し替えます。撃破や増援のたびに呼び直す想定です。
	/// </summary>
	/// <remarks>
	/// 生ポインタを持つので、対象が破棄される前に必ず登録し直してください。
	/// </remarks>
	void SetTargets(const std::vector<IHittable*>& targets);

	/// <summary>
	/// 場から消える機体を、飛んでいる弾の誘導先と持ち主から外します。
	/// </summary>
	/// <remarks>
	/// **機体をプールへ返す直前に必ず呼んでください。**
	///
	/// 弾は誘導先を生ポインタで持っています。機体を作り直さずに使い回すと、
	/// ポインタは生きたまま中身だけが別の機体に入れ替わるので、
	/// **倒した相手を追っていた弾が、新しく湧いた別の敵に吸い込まれます。**
	/// 実体を破棄する方式より見つけにくい壊れ方です（クラッシュしないため）。
	///
	/// 弾そのものは消しません。誘導が切れて直進になるだけです。
	///
	/// **持ち主（`owner`）はあえて消しません。** nullptr にすると持ち主不明の扱いになり、
	/// `IsHostile` が素通しするので、その敵の残弾が他の敵に当たるようになります。
	/// プールは陣営ごとに分かれていて使い回しても陣営は変わらないので、
	/// 指したままにしておくほうが安全です（枠を撃ち抜けなくなるだけで、害はありません）。
	/// </remarks>
	void ClearHomingTarget(const ITargetProvider* gone);

	/// <summary>
	/// ステップの誘導切り。中身は `ClearHomingTarget` と同じです。
	/// </summary>
	/// <remarks>
	/// **結果は同じでも、呼ぶ理由がまったく違うので名前を分けています。**
	/// あちらは「場から消える機体の後始末」、こちらは「避けた」。
	/// 片方を消したくなったときに、もう片方を巻き込まないための線引きです。
	/// </remarks>
	void BreakHoming(const ITargetProvider* dodger) override { ClearHomingTarget(dodger); }

	/// <summary>
	/// 銃口フラッシュを出す先を差します。設定しなければ光りません。
	/// </summary>
	void SetSparkEffect(SparkEffect* spark) { spark_ = spark; }

	/// <summary>
	/// フィールド制限を教えます。渡すと、外へ出た弾がその場で消えます。
	/// </summary>
	/// <remarks>
	/// 参照を持つので、GameScene 側の実体より長生きさせないでください。
	/// nullptr のままなら寿命だけで消えます（制限を切っていても弾は飛び続けます）。
	/// </remarks>
	void SetFieldBounds(const FieldBoundsParameters* bounds) { fieldBounds_ = bounds; }

	void Update();

	/// <summary>ビームを持たない弾（球）を描きます。3Dの不透明パスで呼びます。</summary>
	void Draw(const EwanEngine::Camera& camera);

	/// <summary>
	/// ビームを描きます。加算合成なので**不透明を描き終えた後**に呼んでください。
	/// </summary>
	void DrawBeams(const EwanEngine::Camera& camera);

	void DrawImGui();

	int GetActiveCount() const { return activeCount_; }
	int GetHitCountThisFrame() const { return hitCountThisFrame_; }

private:
	/// <summary>
	/// 弾1発ぶんの当たり判定。当たったら true を返して弾を消します。
	/// </summary>
	/// <remarks>
	/// 点ではなく前フレーム位置からの線分で判定します。弾速が半径を超えると、
	/// 点判定では相手を飛び越した位置でしか評価されずすり抜けます。
	/// </remarks>
	bool ResolveHit(const Bullet& bullet);

	/// <summary>線分と点の最短距離の2乗を返します。</summary>
	static float DistanceSquaredToSegment(const MyMath::Vector3& point,
		const MyMath::Vector3& start, const MyMath::Vector3& end);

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
	int hitCountThisFrame_ = 0;

	/// <summary>当たり判定の対象。所有はしません</summary>
	std::vector<IHittable*> targets_;

	/// <summary>銃口フラッシュの出し先。所有はしません</summary>
	SparkEffect* spark_ = nullptr;

	/// <summary>フィールド制限。nullptr なら制限による消滅はしない</summary>
	const FieldBoundsParameters* fieldBounds_ = nullptr;

	/// <summary>ビームを持たない弾の見た目（共有の球）</summary>
	std::unique_ptr<EwanEngine::Model> model_;

	/// <summary>
	/// ビームの見た目。bullets_ と同じ添字で対応します。
	/// </summary>
	/// <remarks>
	/// `Primitive` は1インスタンス固定なので、弾1発につき1本必要です。
	/// **高さ1・半径1のシリンダーを1度だけ作り、軸ごとのスケールで伸ばします。**
	/// 技ごとに長さが違っても、メッシュを作り直さずに済みます。
	/// </remarks>
	std::array<std::unique_ptr<EwanEngine::Primitive>, kMaxBullets> beams_;

	/// <summary>
	/// 芯の外側に重ねる薄い筒。beams_ と同じ添字で対応します。
	/// </summary>
	/// <remarks>
	/// 縁のぼかしをテクスチャで作れないぶんを、太くて暗い筒を重ねて形で作ります。
	/// halo.radiusScale が0以下の技では触りません（描画も飛ばします）。
	/// </remarks>
	std::array<std::unique_ptr<EwanEngine::Primitive>, kMaxBullets> halos_;

	/// <summary>ビームの向きと大きさを弾に合わせます。</summary>
	void UpdateBeamVisual(size_t index);

	/// <summary>技データでテクスチャを書かなかったときに使う絵</summary>
	static constexpr const char* kDefaultBeamTexture = "resources/gradationLine.png";

	/// <summary>
	/// シリンダーの円周の分割数。
	/// </summary>
	/// <remarks>
	/// 芯だけなら細いので8でも分かりませんが、**ハローは半径が数倍になるので
	/// 多角形の輪郭がはっきり出ます**。ここは太いほうに合わせて決めてください。
	/// </remarks>
	static constexpr uint32_t kBeamSegments = 20;
};
