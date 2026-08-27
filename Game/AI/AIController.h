#pragma once
#include "AIBehaviorTable.h"
#include "AIDirector.h"
#include "Game/Character/IController.h"
#include "Math/MyMath.h"
#include <array>
#include <random>

/// <summary>
/// AIが判断に使う、1フレーム分の周囲の状況。
/// </summary>
/// <remarks>
/// Character を直接参照させないための窓口です。おかげでAIの判断は描画にも
/// モデルにも依存せず、挙動の検証をゲーム起動なしで回せます。
/// </remarks>
struct AISituation {
	MyMath::Vector3 selfPosition = { 0.0f, 0.0f, 0.0f };
	MyMath::Vector3 targetPosition = { 0.0f, 0.0f, 0.0f };

	/// <summary>狙う相手がいるか。いなければ何もしません</summary>
	bool hasTarget = false;

	/// <summary>ブースト残量（0〜1）。低いと無理に飛ばなくなります</summary>
	float boostRate = 1.0f;

	/// <summary>行動不能か（着地硬直・被弾・撃破）。true の間は攻撃権を返します</summary>
	bool isActionLocked = false;

	/// <summary>撃破済みか</summary>
	bool isDefeated = false;
};

/// <summary>
/// 距離帯による行動抽選でCPUを動かすコントローラ。
/// </summary>
/// <remarks>
/// 出力は InputCommand だけです。座標を直接動かすことは絶対にしないでください。
/// プレイヤーと同じ Locomotion / ActionSystem を通すからこそ、
/// 片方を調整すれば両方に効きます。
/// </remarks>
class AIController : public IController {
public:
	/// <summary>調整値</summary>
	struct Parameters {
		/// <summary>
		/// 入力が実際に効くまでの遅延フレーム数。
		/// </summary>
		/// <remarks>
		/// 0だと反応が機械的すぎて理不尽になります。人間らしい甘さはここで作ります。
		/// </remarks>
		int reactionDelayFrames = 8;

		/// <summary>これを下回るとブーストを使う行動を選ばなくなる</summary>
		float boostSaveRate = 0.25f;
	};

	void Initialize(AIDirector* director, const AIBehaviorTable* table, uint32_t randomSeed);

	/// <summary>
	/// 1機ぶんの思考を初期状態へ戻します（**出撃のたびに呼びます**）。
	/// </summary>
	/// <remarks>
	/// **乱数の続きは切りません。** 種まで戻すと、湧くたびに同じ動きを繰り返します。
	///
	/// 戻すのは「今どう動いている最中か」だけです。**特に入力の遅延**は、
	/// 数フレーム前の入力を溜めて後から出す作りなので、ここを消さないと
	/// **前の個体が撃とうとしていた1発が、次に湧いた機体から出ます**
	/// （ミッション中の敵を撃たせたままプラクティスへ入ると、的が1発撃ってきました）。
	///
	/// 攻撃権も返します。持ったまま場を去ると、その枠が埋まったままになって
	/// 誰も撃てなくなります。
	/// </remarks>
	void Reset();

	/// <summary>この機体まわりの状況を渡します。Update より先に呼んでください。</summary>
	void SetSituation(const AISituation& situation) { situation_ = situation; }

	void Update() override;

	const InputCommand& GetCommand() const override { return delayedCommand_; }

	Parameters& GetParameters() { return parameters_; }

	/// <summary>今の距離帯と選択中の行動を返します（デバッグ表示用）。</summary>
	const char* GetZoneName() const;
	const char* GetActionName() const;

	void DrawImGui(const char* label);

private:
	/// <summary>行動を選び直します。</summary>
	void PickAction();

	/// <summary>選択中の行動を InputCommand に変換します。</summary>
	InputCommand BuildCommand() const;

	/// <summary>対象への水平方向の向き（正規化済み）。対象が無ければゼロ</summary>
	MyMath::Vector3 GetDirectionToTarget() const;

	static const char* GetActionName(AIAction action);

	AIDirector* director_ = nullptr;
	const AIBehaviorTable* table_ = nullptr;

	Parameters parameters_;
	AISituation situation_;

	std::mt19937 random_;

	AIAction currentAction_ = AIAction::Wait;
	const AIZone* currentZone_ = nullptr;

	/// <summary>今の行動を続ける残りフレーム数</summary>
	int remainingFrames_ = 0;

	/// <summary>今の行動が攻撃権を握っているか</summary>
	bool holdsToken_ = false;

	/// <summary>Strafe の回り込み方向（+1 / -1）。抽選のたびに決め直す</summary>
	float strafeSign_ = 1.0f;

	/// <summary>
	/// この行動を選んだ最初のフレームか。
	/// </summary>
	/// <remarks>
	/// **「押した瞬間」の入力を1フレームだけ出すためのものです。**
	/// 人間のコントローラは2度押しを検出したフレームにしか `boostDashTrigger` を立てません。
	/// AIが立てっぱなしにすると、BD中も毎フレーム発動判定が通って
	/// **初動コスト（12）が毎フレーム引かれ、8フレームでオーバーヒートします。**
	/// 状態も毎フレーム入り直すので、BDのモーションが1フレーム目から進みません。
	///
	/// 押しっぱなしで意味がある入力（`jump` / `move` / 射撃・格闘のトリガー）は
	/// これを見ずに出し続けてください。射撃と格闘は技が終わるたびに出し直したいので、
	/// 立てっぱなしのほうが正しい挙動です。
	/// </remarks>
	bool isActionFirstFrame_ = false;

	/// <summary>
	/// 反応遅延用のリングバッファ。
	/// </summary>
	/// <remarks>
	/// 生成した入力をそのまま出さず、数フレーム前のものを出します。
	/// 「気づくのが少し遅い」という人間らしさが、これだけで出ます。
	/// </remarks>
	static constexpr int kMaxReactionDelay = 60;
	std::array<InputCommand, kMaxReactionDelay> commandHistory_{};
	int historyCursor_ = 0;

	InputCommand delayedCommand_;
};
