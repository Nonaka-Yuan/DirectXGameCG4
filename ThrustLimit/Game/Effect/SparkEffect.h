#pragma once
#include "EwanEngine.h"
#include <array>
#include <memory>

/// <summary>
/// 点で起きる一瞬のエフェクト（被弾の火花と銃口フラッシュ）。
/// </summary>
/// <remarks>
/// **被弾は攻撃の出どころで分けていません。** 弾も格闘も
/// `Character::ApplyHit` に合流するので、そこから1本呼べば両方に効きます
/// （当たった位置は `HitInfo::position` が運びます）。
/// 攻撃を増やすたびにエフェクトを書き足さずに済むのが狙いです。
///
/// 中身は「広がって消えるリング（`Primitive`）」と「散る火花（`GPUParticle`）」の
/// 2つで、どちらも**加算合成**です。
///
/// GPUParticle は1インスタンスにつきエミッターが1つなので、
/// **同じフレームに複数箇所で起きる**ぶんだけプールを持って順番に使います。
/// </remarks>
class SparkEffect {
public:
	/// <summary>1回ぶんの見た目の指定</summary>
	struct Spec {
		/// <summary>火花の数</summary>
		int sparkCount = 24;
		/// <summary>火花の飛ぶ速さ（1フレームあたりの距離）</summary>
		float sparkSpeed = 0.45f;
		/// <summary>
		/// 火花の太さ（飛ぶ向きに対して横）。
		/// </summary>
		/// <remarks>
		/// **粒は飛んでいく向きを向きます**（`GPUParticle.VS.hlsl`）。
		/// 長さを太さより大きくすると、細長い破片が散らばる見た目になります。
		/// </remarks>
		float sparkWidth = 1.00f;

		/// <summary>火花の長さ（飛ぶ向き）</summary>
		float sparkLength = 4.00f;
		/// <summary>火花の寿命（秒）</summary>
		float sparkLife = 5.30f;

		/// <summary>リングの最終的な半径。0以下ならリングを出しません</summary>
		float ringRadius = 7.75f;
		/// <summary>リングが広がりきるまでの時間（秒）</summary>
		float ringDuration = 0.18f;

		/// <summary>色。加算合成なので明るいほど強く出ます</summary>
		MyMath::Vector3 color = { 1.0f, 0.85f, 0.55f };
	};

	void Initialize();

	/// <summary>
	/// 1回ぶん出します。
	/// </summary>
	/// <param name="position">起きた場所（ワールド）</param>
	/// <param name="direction">飛び散る中心の向き。火花はこの周りに散ります</param>
	void Spawn(const MyMath::Vector3& position, const MyMath::Vector3& direction, const Spec& spec);

	/// <summary>1フレーム進めます（`GameScene::Update` から）。</summary>
	void Update();

	/// <summary>3Dの不透明を描き終えた後に呼びます。</summary>
	void Draw(const EwanEngine::Camera& camera);

	/// <summary>
	/// 出ている火花とリングを全部消します（やり直し用）。
	/// </summary>
	/// <remarks>
	/// 弾は `alive=false` で描画からも外れますが、**火花は自分の寿命で消えるまで
	/// 残ります。** やり直した直後に前の戦闘の光が残っていると、
	/// 「弾が消えていない」ように見えるのはこれです。
	/// </remarks>
	void Clear();

	/// <summary>被弾の火花の既定値。ImGuiで触れるように参照で返します。</summary>
	Spec& GetHitSpec() { return hitSpec_; }
	Spec& GetMuzzleSpec() { return muzzleSpec_; }

	void DrawImGui();

private:
	/// <summary>
	/// 火花のエミッター。同じフレームに複数箇所で起きるぶんだけ持ちます。
	/// </summary>
	/// <remarks>
	/// 使い回しても、**既に出た粒は自分の座標を持っている**ので巻き添えにはなりません。
	/// 足りないのは「同じフレームに kPoolSize 箇所より多く起きた」ときだけで、
	/// そのときは古いほうが上書きされます。
	/// </remarks>
	std::array<std::unique_ptr<EwanEngine::GPUParticle>, 4> sparks_;
	int nextSpark_ = 0;

	/// <summary>広がって消えるリング。こちらも同時に出るぶんだけ持ちます</summary>
	std::array<std::unique_ptr<EwanEngine::Primitive>, 8> rings_;
	int nextRing_ = 0;

	/// <summary>デバッグ用。Spawn が呼ばれた回数</summary>
	int spawnCount_ = 0;

	Spec hitSpec_;
	Spec muzzleSpec_;

	/// <summary>
	/// 火花の絵。
	/// </summary>
	/// <remarks>
	/// **縦（V方向）に走る筋**として描いてあります。粒は飛んでいく向きを向くので、
	/// 絵の縦がそのまま飛ぶ向きになります。丸い絵を伸ばすと角の丸い棒にしか見えません。
	/// </remarks>
	static constexpr const char* kSparkTexture = "resources/sparkStreak.png";
	/// <summary>リングの絵</summary>
	static constexpr const char* kRingTexture = "resources/thrusterParticle.png";

	static constexpr uint32_t kMaxParticlesPerSpark = 128;
};
