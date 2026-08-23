#pragma once
#include "EwanEngine.h"
#include "Game/Character/Locomotion.h"
#include <array>
#include <memory>

/// <summary>
/// バーニアの噴射エフェクト（機体1機ぶん）。
/// </summary>
/// <remarks>
/// **見た目だけのクラスです。** 移動層の状態を読むだけで、こちらから移動層へ何も返しません。
/// 「アニメーションを挙動の根拠にしない」と同じ理由で、**エフェクトの都合で
/// Locomotion に状態を足さないでください。**
///
/// GPUParticle は **1インスタンスにつきエミッターが1つ**なので、
/// ノズルの数だけインスタンスを持ちます（バックパックの左右で2つ）。
/// 機体ごとに1つ作る前提なので、敵に付けるときは `GameScene` で機体ぶん生やすだけです。
///
/// 調整値は `ThrusterParameters` に切り出して**全機で共有**します。
/// 1機だけ設定が違う、という状態を作れないようにするためです。
/// </remarks>

/// <summary>噴射の調整値。全機で共有します。</summary>
struct ThrusterParameters {
	// --- ノズルの位置 ---
	/// <summary>
	/// `body` ボーンから見たノズルの位置（x:右 y:上 z:前）。
	/// </summary>
	/// <remarks>
	/// **左のノズルはxを反転して置きます。** バックパックは左右対称なので、
	/// 片側だけ動かせば両方そろうほうが詰めやすいためです。
	/// リグにバーニアのボーンが無いので、胸（`body`）からのオフセットで代用しています。
	/// ボーンを足したら、ここは 0 に近づいて `ThrusterEffect` の参照ボーン名だけ変わります。
	/// </remarks>
	MyMath::Vector3 nozzleOffset{ 0.45f, 1.120f, -0.50f };

	// --- 噴き方 ---
	/// <summary>機体から見た噴射の向き（正規化しなくてよい。x:右 y:上 z:前）</summary>
	MyMath::Vector3 jetDirection{ -0.04f, -1.0f, -1.0f };
	/// <summary>噴射の勢い（1フレームあたりの距離）</summary>
	float jetSpeed = 0.22f;
	/// <summary>向きのばらつき。大きいほど広がって散る</summary>
	float jetSpread = 0.23f;
	/// <summary>噴射口の太さ（発生位置の散らばり）</summary>
	float emitRadius = 0.12f;

	// --- 量 ---
	/// <summary>1回の発生で出す粒の数</summary>
	int emitCount = 56;
	/// <summary>発生の間隔（秒）。0.0167でおよそ毎フレーム</summary>
	float emitFrequency = 0.001f;
	/// <summary>ステップの踏み出しで一度に吹く量</summary>
	int stepBurstCount = 24;

	// --- 粒 ---
	float minLifeTime = 0.12f;
	float maxLifeTime = 0.26f;
	float minScale = 0.70f;
	float maxScale = 1.20f;
	/// <summary>1フレームあたりの大きさの倍率。1未満で縮みます</summary>
	float scalePerFrame = 0.90f;

	// --- 色（テクスチャは白で作って、色はここで付ける） ---
	MyMath::Vector3 startColorMin{ 0.55f, 0.75f, 1.00f };
	MyMath::Vector3 startColorMax{ 1.00f, 1.00f, 1.00f };
	/// <summary>寿命の終わりに向かって寄っていく色</summary>
	MyMath::Vector3 endColor{ 0.15f, 0.30f, 0.90f };
	/// <summary>1フレームあたり endColor へ寄せる割合。0で色は変わらない</summary>
	float endColorRate = 0.12f;

	// --- 状態ごとの強さ（0で出さない） ---
	/// <remarks>
	/// 噴射の量と勢いに掛かります。**どの状態で焚くかはここだけで決まります。**
	/// 地上と落下は既定で0です（落下は慣性で落ちているだけなので焚きません）。
	/// </remarks>
	float intensityRise = 1.0f;
	float intensityBoostDash = 1.6f;
	float intensityStep = 1.0f;
	float intensityAction = 0.8f;  ///< 格闘の突進など、技が浮かせているあいだ
	float intensityGround = 0.0f;
	float intensityFall = 0.0f;

	/// <summary>ImGuiに調整UIを出します。</summary>
	void DrawImGui();
};

/// <summary>機体1機ぶんの噴射エフェクト。</summary>
class ThrusterEffect {
public:
	/// <summary>
	/// 機体から毎フレーム渡してもらう、噴射を決めるための情報。
	/// </summary>
	/// <remarks>
	/// `Character` の中身を直接見に行かないのは、敵味方どちらにも同じ形で
	/// 付けられるようにするためです。
	/// </remarks>
	struct EmitContext {
		/// <summary>ノズルの基準になるボーンのワールド行列</summary>
		MyMath::Matrix4x4 jointWorldMatrix{};
		/// <summary>そのボーンが取れたか。取れなければ噴射を出しません</summary>
		bool hasJoint = false;
		/// <summary>機体の向き（ラジアン）。噴射の向きをここから回します</summary>
		float facingYaw = 0.0f;
		/// <summary>移動状態</summary>
		Locomotion::State state = Locomotion::State::Ground;
		/// <summary>この状態に入ってからの経過フレーム。ステップの踏み出しを見るのに使います</summary>
		int stateFrame = 0;
		/// <summary>技が空中で機体を保持しているフレームか（格闘の突進）</summary>
		bool isActionHovering = false;
	};

	/// <param name="parameters">全機で共有する調整値。実体の寿命はこのクラスより長いこと</param>
	void Initialize(const ThrusterParameters* parameters, uint32_t textureHandle);

	/// <summary>噴射するかを決めて、エミッターへ流し込みます。</summary>
	void Emit(const EmitContext& context);

	/// <summary>
	/// パーティクルを1フレーム進めます。
	/// </summary>
	/// <remarks>
	/// 中でコンピュートシェーダをディスパッチします。コマンドリストはフレームを
	/// またいで開いているので、`GameScene::Update` から呼んで問題ありません。
	/// </remarks>
	void Update();

	/// <summary>3Dの描画パスの中で呼びます（`Model::PostDraw` の後）。</summary>
	void Draw(const EwanEngine::Camera& camera);

private:
	/// <summary>ノズル1つ分の設定をエミッターへ書き込みます。</summary>
	void ApplyNozzle(EwanEngine::GPUParticle& particle, const EmitContext& context,
		float sideSign, float intensity);

	/// <summary>状態から噴射の強さを引きます。0なら焚きません。</summary>
	float GetIntensity(const EmitContext& context) const;

	const ThrusterParameters* parameters_ = nullptr;

	/// <summary>左右のノズル。GPUParticleは1つにつきエミッターが1つなので分けています</summary>
	std::array<std::unique_ptr<EwanEngine::GPUParticle>, 2> nozzles_;

	/// <summary>1ノズルが同時に抱えられる粒の数。寿命が短いのでこれで足ります</summary>
	static constexpr uint32_t kMaxParticlesPerNozzle = 256;

	/// <summary>
	/// 噴射の絵。
	/// </summary>
	/// <remarks>
	/// **黒背景の白いぼかし円**を想定しています。`Particle2D.PS.hlsl` が輝度から
	/// アルファを作るので、アルファチャンネルは要りません（黒が透明になります）。
	/// 色は付けずに白で作ってください。色は `ThrusterParameters` 側で乗せます。
	/// </remarks>
	static constexpr const char* kTexturePath = "resources/circle.png";
};
