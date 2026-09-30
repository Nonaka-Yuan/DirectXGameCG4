#pragma once
#include <vector>

/// <summary>
/// 敵全体の攻撃権を配分する管理役。
/// </summary>
/// <remarks>
/// 1v多数では、これが無いとゲームが成立しません。敵8体が同時に撃ってきたら
/// 回避不能になるだけで、difficulty ではなく理不尽になります。
///
/// 敵の強さは個体の性能ではなく、ここのトークン数で調整してください。
/// 難易度設定もこの数値を触るだけで済みます。個体を強くする方向に逃げると、
/// 1体でも複数体でも同じように破綻します。
///
/// 描画にも入力にも依存しないので、挙動の検証はゲーム起動なしで回せます。
/// </remarks>
class AIDirector {
public:
	enum class AttackType {
		Ranged, ///< 射撃
		Melee,  ///< 格闘（M5で使用）
	};

	/// <summary>調整値</summary>
	struct Parameters {
		/// <summary>同時に射撃してよい敵の数</summary>
		int rangedTokens = 2;

		/// <summary>同時に格闘を仕掛けてよい敵の数</summary>
		int meleeTokens = 1;

		/// <summary>
		/// トークンを掴んだままにできる上限フレーム数。
		/// </summary>
		/// <remarks>
		/// 返し忘れや、撃つ前に撃破された敵がトークンを抱えたままになると、
		/// 誰も攻撃できない膠着が起きます。時間で強制的に回収します。
		/// </remarks>
		int holdLimitFrames = 120;
	};

	void Initialize();

	/// <summary>期限切れのトークンを回収します。毎フレーム、敵の更新より先に呼んでください。</summary>
	void Update();

	/// <summary>
	/// 攻撃権を要求します。
	/// </summary>
	/// <param name="requester">要求者を識別するポインタ（AIController自身を渡す想定）</param>
	/// <returns>空きが無ければ false。その場合は攻撃せず牽制や待機に回してください</returns>
	/// <remarks>既に同じ種別を持っている場合は true を返します（二重取得にはなりません）。</remarks>
	bool RequestToken(const void* requester, AttackType type);

	/// <summary>攻撃権を返します。撃ち終わったとき、撃破されたときに必ず呼んでください。</summary>
	void ReleaseToken(const void* requester);

	/// <summary>指定の要求者が攻撃権を持っているか。</summary>
	bool HasToken(const void* requester) const;

	/// <summary>
	/// 敵の思考を止めます（デバッグ用）。
	/// </summary>
	/// <remarks>
	/// 止まるのは思考だけで、機体そのものは動き続けます。空中で止めれば落ちてきますし、
	/// 被弾もします。「入力が来なくなる」だけなので、Locomotion や当たり判定の側に
	/// 特別扱いを持ち込まずに済みます。
	/// </remarks>
	void SetPaused(bool paused);

	/// <summary>
	/// シーンの都合で思考を止めます（決着の後など）。
	/// </summary>
	/// <remarks>
	/// **デバッグの停止（`SetPaused`）とは別に持ちます。** 1つの旗を共有すると、
	/// シーン側が毎フレーム書き込んでデバッグのボタンが効かなくなります。
	/// どちらか一方でも立っていれば止まります。
	/// </remarks>
	void SetSuspended(bool suspended) { isSuspended_ = suspended; }

	bool IsPaused() const { return isPaused_ || isSuspended_; }

	int GetUsedTokens(AttackType type) const;

	Parameters& GetParameters() { return parameters_; }

	void DrawImGui();

	/// <summary>
	/// 停止トグルのボタンを描きます。
	/// </summary>
	/// <remarks>
	/// 折りたたみの中に埋めると押しづらいので、常時見える場所から呼ぶ想定です。
	/// 同じラベルのボタンを1フレームに2回描くとImGuiのIDが衝突するので、
	/// 呼ぶのは1箇所だけにしてください（DrawImGui からは呼びません）。
	/// </remarks>
	void DrawPauseButton();

private:
	struct Holder {
		const void* requester = nullptr;
		AttackType type = AttackType::Ranged;
		int heldFrames = 0;
	};

	int GetLimit(AttackType type) const;

	Parameters parameters_;
	std::vector<Holder> holders_;
	bool isPaused_ = false;

	/// <summary>シーンによる停止。デバッグの停止とは別勘定</summary>
	bool isSuspended_ = false;
};
