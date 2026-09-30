#pragma once
#include "EwanEngine.h"
#include <array>
#include <memory>
#include <vector>

/// <summary>
/// 撃破の爆発。**全機で1つ**を共有します。
/// </summary>
/// <remarks>
/// `SparkEffect` と同じく、起きる場所がそのつど違うだけで持ち主はいないので、
/// 機体ごとに分ける意味がありません（機体ごとに持つのは `ThrusterEffect` だけです。
/// あちらは出しっぱなしなので、GPUParticle のエミッターを1機に1本占有する必要があります）。
///
/// 被弾の火花との決定的な違いは**時間差**です。火花は一瞬の点ですが、爆発が爆発に見えるのは
/// 「閃光 → 火球 → 衝撃波 → 遅れて追い爆発」が数十フレームに散らばるからです。
/// そのためこのクラスは小さなタイムラインを持ちます。
///
/// **タイムラインは60fps基準の整数フレームで持ちます。** 秒に落とすのは
/// `Primitive::Play` と `GPUParticle` の寿命へ渡す直前だけです（あちらのAPIが秒を要求するため）。
/// </remarks>
class ExplosionEffect {
public:
	/// <summary>爆発1回ぶんの見た目の指定</summary>
	struct Spec {
		// --- 火球 ---
		/// <summary>
		/// 火球の最終的な半径。**球（blastRadius）より小さくしてください。**
		/// </summary>
		/// <remarks>
		/// この板は白熱した芯です。球より大きいと球を覆い隠してしまい、
		/// 立体が見えなくなります（爆発が板1枚に見える原因になります）。
		/// </remarks>
		float fireballRadius = 5.0f;
		/// <summary>火球が広がりきるまでのフレーム数</summary>
		int fireballFrames = 26;
		/// <summary>火球の色。加算合成なので明るいほど強く出る</summary>
		MyMath::Vector3 fireballColor = { 1.00f, 0.62f, 0.22f };

		// --- 閃光 ---
		/// <summary>最初の一瞬だけ出る白い膨張。0以下なら出さない</summary>
		float flashRadius = 4.0f;
		int flashFrames = 7;
		MyMath::Vector3 flashColor = { 1.00f, 0.96f, 0.86f };

		// --- 球（膨張する火の玉）---
		/// <summary>
		/// 立体の球が膨らんで消えます。0以下なら出しません。
		/// </summary>
		/// <remarks>
		/// 火球（リング）がカメラを向く板なのに対して、こちらは**本物の球**です。
		/// 板だけだと真横から見ても真上から見ても同じ絵になるので、
		/// 高いところで爆発したときに奥行きが出ません。
		/// </remarks>
		float blastRadius = 7.5f;
		int blastFrames = 22;
		/// <summary>膨らみ始める大きさの比。小さくするほど「弾ける」</summary>
		float blastStartRate = 0.12f;
		/// <summary>UVスクロール速度（**1秒あたり**。Primitive のAPIがそう解釈します）。炎が表面を流れて見える</summary>
		MyMath::Vector2 blastScroll = { 0.15f, -0.55f };
		MyMath::Vector3 blastColor = { 1.00f, 0.70f, 0.30f };

		// --- 衝撃波 ---
		/// <summary>外へ走る細いリング。0以下なら出さない</summary>
		float shockRadius = 12.0f;
		int shockFrames = 20;
		/// <summary>閃光から何フレーム遅れて走り出すか</summary>
		int shockDelay = 4;
		MyMath::Vector3 shockColor = { 1.00f, 0.80f, 0.50f };

		// --- 追い爆発 ---
		/// <summary>本体の後に出す小さい火球の数。0なら出さない</summary>
		int secondaryCount = 3;
		/// <summary>追い爆発の間隔フレーム</summary>
		int secondaryInterval = 9;
		/// <summary>1発目の追い爆発が出るまでのフレーム</summary>
		int secondaryDelay = 12;
		/// <summary>本体に対する大きさの比</summary>
		float secondaryScale = 0.45f;
		/// <summary>本体の中心からどれだけ散らすか</summary>
		float secondarySpread = 3.0f;

		// --- 破片 ---
		int debrisCount = 40;
		float debrisSpeed = 0.75f;
		float debrisWidth = 0.35f;
		float debrisLength = 3.2f;
		/// <summary>破片の寿命（秒）。GPUParticle が秒を要求するのでここだけ秒</summary>
		float debrisLife = 0.9f;
		MyMath::Vector3 debrisColor = { 1.00f, 0.72f, 0.35f };
	};

	void Initialize();

	/// <summary>
	/// 1回ぶん出します。
	/// </summary>
	/// <param name="position">爆発の中心（ワールド）。`Character::GetCenterPosition` を渡す想定です</param>
	/// <param name="scale">機体ごとの大きさの比（`MachineSpec::explosionScale`）</param>
	/// <remarks>
	/// 位置に機体の中心をそのまま渡せば、浮いている機体は空中で、地上機は胸の高さで爆発します
	/// （`centerHeight` と `floatHeight` がすでに効いているため、ここで足すものはありません）。
	/// </remarks>
	void Spawn(const MyMath::Vector3& position, float scale = 1.0f);

	/// <summary>1フレーム進めます（`GameScene::Update` から）。</summary>
	void Update();

	/// <summary>3Dの不透明を描き終えた後に呼びます。</summary>
	void Draw(const EwanEngine::Camera& camera);

	/// <summary>
	/// 出ている爆発を全部消します（やり直し用）。
	/// </summary>
	/// <remarks>
	/// **時間差の予約（`pending_`）も捨てます。** ここを残すと、
	/// やり直した後の画面に前の戦闘の追い爆発が湧きます。
	/// </remarks>
	void Clear();

	void DrawImGui();

	/// <summary>既定値。ImGuiで触れるように参照で返します。</summary>
	Spec& GetSpec() { return spec_; }

private:
	/// <summary>まだ出していない、時間差で出す1発ぶんの予約</summary>
	struct Pending {
		int remainingFrames = 0;
		MyMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
		float radius = 0.0f;
		int frames = 1;
		MyMath::Vector3 color{ 1.0f, 1.0f, 1.0f };
	};

	/// <summary>プールから次のリングを1枚借りて再生します</summary>
	void PlayRing(const MyMath::Vector3& position, float radius, int frames,
		const MyMath::Vector3& color, float startScaleRate);

	/// <summary>60fps基準の整数フレームを、API が要求する秒へ落とします</summary>
	static float ToSeconds(int frames);

	/// <summary>
	/// 火球・閃光・衝撃波はすべてこのリングで出します。
	/// </summary>
	/// <remarks>
	/// 1回の爆発で本体＋追い爆発ぶんを使うので、火花より多めに持ちます。
	/// 足りないと古いものが上書きされて、途中で消えたように見えます。
	/// </remarks>
	std::array<std::unique_ptr<EwanEngine::Primitive>, 24> rings_;
	int nextRing_ = 0;

	/// <summary>
	/// 膨張する球。1回の爆発で1つしか使わないので、同時爆発数ぶんで足ります。
	/// </summary>
	std::array<std::unique_ptr<EwanEngine::Primitive>, 6> blasts_;
	int nextBlast_ = 0;

	/// <summary>破片。同じフレームに複数箇所で爆発するぶんだけ持ちます</summary>
	std::array<std::unique_ptr<EwanEngine::GPUParticle>, 4> debris_;
	int nextDebris_ = 0;

	/// <summary>時間差で出す予約。毎フレーム減らして0になったら出します</summary>
	std::vector<Pending> pending_;

	Spec spec_;

	/// <summary>デバッグ用。Spawn が呼ばれた回数</summary>
	int spawnCount_ = 0;

	/// <summary>球の向きと追い爆発の散らしに使う。見た目だけなので再現性は要らない</summary>
	uint32_t random_ = 12345u;

	/// <summary>
	/// 火球・閃光・衝撃波の絵。
	/// </summary>
	/// <remarks>
	/// **リングのUVは「円」ではなく「帯」です。** U が円周方向（1周で0→1）、
	/// V が外周(0)〜内周(1) なので、描くのは横に伸びた帯になります。
	/// 内径0で使うので V=1 が中心です。つまり**帯の下端が中心、上端が外周**。
	/// 円の絵を描くと円周方向に引き伸ばされます。
	/// </remarks>
	static constexpr const char* kFireballTexture = "resources/effects/explosionFireball.png";
	/// <summary>衝撃波の絵。細い明るい線が1本あるだけの帯</summary>
	static constexpr const char* kShockTexture = "resources/effects/explosionShock.png";
	/// <summary>
	/// 膨張する球の絵。
	/// </summary>
	/// <remarks>
	/// **リングの「帯」とは別の張り方です。** 球のUVは緯度経度で、
	/// U が経度（1周で0→1）、V が上の極(0)〜下の極(1) の**世界地図**になります。
	/// 極では横が一点に潰れるので、上下の端に細かい模様を置かないでください。
	///
	/// 加算・カリング無し・深度書き込み無しだと表と裏が同じだけ重なって明るさが均一になり、
	/// **無地だと平らな円と区別がつきません。** 立体感はこの絵の模様が担います。
	/// </remarks>
	static constexpr const char* kBlastTexture = "resources/effects/explosionBlast.png";
	/// <summary>
	/// 破片の絵。
	/// </summary>
	/// <remarks>
	/// **縦（V方向）に走る筋**として描きます。粒は飛んでいく向きを向くので、
	/// 絵の縦がそのまま飛ぶ向きになります（`SparkEffect` の火花と同じ約束）。
	/// </remarks>
	static constexpr const char* kDebrisTexture = "resources/sparkStreak.png";

	static constexpr uint32_t kMaxParticlesPerBurst = 128;
};
