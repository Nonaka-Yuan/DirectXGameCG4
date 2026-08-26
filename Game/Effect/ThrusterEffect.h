#pragma once
#include "EwanEngine.h"
#include "Game/Character/Locomotion.h"
#include <memory>
#include <string>
#include <vector>

/// <summary>
/// バーニアの噴射エフェクト（機体1機ぶん）。
/// </summary>
/// <remarks>
/// **見た目だけのクラスです。** 移動層の状態を読むだけで、こちらから移動層へ何も返しません。
/// 「アニメーションを挙動の根拠にしない」と同じ理由で、**エフェクトの都合で
/// Locomotion に状態を足さないでください。**
///
/// GPUParticle は **1インスタンスにつきエミッターが1つ**なので、
/// ノズルの数だけインスタンスを持ちます。
///
/// 調整値は**機体ごと**に `resources/effects/&lt;機体名&gt;.json` から読みます
/// （`ThrusterTable`）。技表・AI表と同じ形で、同じ機体なら全個体で1つを共有します。
/// </remarks>

/// <summary>ノズル1基ぶんの置き場所</summary>
struct ThrusterNozzle {
	/// <summary>基準ボーンから見た位置（x:右 y:上 z:前）</summary>
	MyMath::Vector3 offset{ 0.45f, 1.12f, -0.50f };

	/// <summary>
	/// Xを反転したもう1基を対で作るか。
	/// </summary>
	/// <remarks>
	/// バックパックのように左右対称な位置は、片方だけ書いて対にするほうが詰めやすいです。
	/// 中央に1基だけ置きたいときは false にしてください。
	/// </remarks>
	bool mirror = true;

	/// <summary>このノズルだけ噴射を強める／弱める倍率</summary>
	float scale = 1.0f;
};

/// <summary>
/// 噴射の調整値。機体1種類につき1つです。
/// </summary>
struct ThrusterParameters {
	/// <summary>
	/// 噴射の絵。
	/// </summary>
	/// <remarks>
	/// **黒背景の白いぼかし円**を想定しています。`Particle2D.PS.hlsl` が輝度から
	/// アルファを作るので、アルファチャンネルは要りません（黒が透明になります）。
	/// 色は付けずに白で作ってください。色はこの構造体の側で乗せます。
	/// </remarks>
	std::string texturePath = "resources/thrusterParticle.png";

	/// <summary>
	/// ノズルの一覧。
	/// </summary>
	/// <remarks>
	/// **機体ごとに数が違う前提です**（バックパックだけの機体、脚部にも持つ機体…）。
	/// 1基につき GPUParticle が1つ増えるので、増やしすぎるとディスパッチも増えます。
	/// </remarks>
	std::vector<ThrusterNozzle> nozzles{ ThrusterNozzle{} };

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

	/// <summary>実際に必要なエミッターの数（mirror は2基ぶん）。</summary>
	int CountEmitters() const;

	/// <summary>JSONから読み込みます。ファイルが無ければ false（既定値のまま）。</summary>
	static bool Load(ThrusterParameters& out, const std::string& filePath);

	/// <summary>今の値をJSONへ書き出します。</summary>
	static bool Save(const ThrusterParameters& parameters, const std::string& filePath);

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

		/// <summary>
		/// 移動状態から引かずに、強さを直接指定する（負の値で無効）。
		/// </summary>
		/// <remarks>
		/// **動いていない機体に焚かせるためのものです**（タイトルの絵など）。
		/// 移動層を持たない置物には `state` が無いので、状態から強さを引けません。
		///
		/// 戦闘中の機体には使わないでください。**焚く条件を状態から切り離すと、
		/// 「オーバーヒート中なのに噴いている」のような嘘がすぐ出ます。**
		/// </remarks>
		float intensityOverride = -1.0f;
	};

	/// <summary>
	/// 機体名から設定を引いて初期化します。
	/// </summary>
	/// <param name="modelName">`resources/effects/&lt;機体名&gt;.json` を読みます</param>
	/// <remarks>
	/// 設定は `ThrusterTable` が機体名でキャッシュしているので、同じ機体が何体いても
	/// 読み込みは1回です。**個体ごとに設定を変えられないのは意図です**
	/// （同じ機体なのに1体だけ噴き方が違う、を作れないようにするため）。
	/// </remarks>
	void Initialize(const std::string& modelName);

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

	/// <summary>
	/// 噴き出している粒を全部消します（やり直し・退場用）。
	/// </summary>
	/// <remarks>
	/// 機体を別の場所へ出し直すときに呼びます。粒は出た場所に置き去りになるので、
	/// 消さないと**前にいた場所に噴射だけが残ります。**
	/// </remarks>
	void Clear();

private:
	/// <summary>
	/// ノズルの数とテクスチャを設定に合わせ直します。
	/// </summary>
	/// <remarks>
	/// ImGuiでノズルを増減できるようにしてあるので、毎フレーム見比べて追従します。
	/// 変化が無いフレームは何もしません。
	/// </remarks>
	void SyncEmitters();

	/// <summary>ノズル1基ぶんの設定をエミッターへ書き込みます。</summary>
	void ApplyNozzle(EwanEngine::GPUParticle& particle, const EmitContext& context,
		const ThrusterNozzle& nozzle, float sideSign, float intensity);

	/// <summary>状態から噴射の強さを引きます。0なら焚きません。</summary>
	float GetIntensity(const EmitContext& context) const;

	/// <summary>機体名で引いた設定。実体は ThrusterTable が持ちます</summary>
	ThrusterParameters* parameters_ = nullptr;

	/// <summary>ノズルぶんのエミッター。GPUParticleは1つにつきエミッターが1つ</summary>
	std::vector<std::unique_ptr<EwanEngine::GPUParticle>> emitters_;

	/// <summary>今読み込んであるテクスチャ。設定で差し替えられたら読み直す</summary>
	std::string loadedTexturePath_;
	uint32_t textureHandle_ = 0;

	/// <summary>1ノズルが同時に抱えられる粒の数</summary>
	static constexpr uint32_t kMaxParticlesPerNozzle = 512;

	/// <summary>ノズルの数の上限。増やしすぎてディスパッチが膨らむのを止める歯止め</summary>
	static constexpr int kMaxEmitters = 16;
};
