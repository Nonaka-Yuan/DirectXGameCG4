#pragma once
#include "ActionTable.h"
#include "Game/Battle/BulletSpawner.h"
#include "Game/Battle/HitInfo.h"
#include "Game/Character/InputCommand.h"
#include "Math/MyMath.h"
#include <vector>

/// <summary>
/// 技の発生・持続・硬直・弾数・キャンセルを司る層。
/// </summary>
/// <remarks>
/// Locomotion（移動層）と並行して走る2軸目です。「移動しながら射撃」は
/// 2つの層が同時に動いているだけで、組み合わせを状態として持ちません。
///
/// 硬直中の移動禁止は FilterCommand で入力を伏せる形で表現します。
/// Locomotion 側に「今は技中か」を教える必要が無いので、あちらは何も変わりません。
///
/// Locomotion と同様、このクラスは描画に一切依存しません。
/// フレームデータの検証をゲームを起動せずに回せる状態を保ってください。
/// </remarks>
class ActionSystem {
public:
	/// <summary>技の進行段階</summary>
	enum class Phase {
		None,     ///< 技を出していない
		Startup,  ///< 発生中。まだ弾は出ていない
		Active,   ///< 持続中。この最初のフレームで発射する
		Recovery, ///< 硬直中
	};

	/// <summary>
	/// 技の発動に必要な、この機体まわりの情報。
	/// </summary>
	/// <remarks>
	/// ActionSystem が Character を直接参照しないで済むように、必要なものだけ渡します。
	/// </remarks>
	struct Context {
		/// <summary>機体の足元座標</summary>
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
		/// <summary>機体の向き（ラジアン）</summary>
		float facingYaw = 0.0f;

		/// <summary>弾の発射先。nullptr なら撃てません</summary>
		IBulletSpawner* bullets = nullptr;

		/// <summary>誘導先。nullptr なら直進します</summary>
		const ITargetProvider* target = nullptr;

		/// <summary>誘導させてよい距離内か（赤ロック）。false なら誘導を切ります</summary>
		bool isRedLock = false;

		/// <summary>技を出せない状態か（着地硬直・オーバーヒート・被弾・撃破）</summary>
		bool isActionLocked = false;

		/// <summary>撃った本人。自分の弾に当たらないようにするために弾へ渡します</summary>
		const IHittable* owner = nullptr;
	};

	void Initialize(const ActionTable* table);

	/// <summary>
	/// 1フレーム分の技の処理を行います。Locomotion より先に呼んでください。
	/// </summary>
	void Update(const InputCommand& command, const Context& context);

	/// <summary>
	/// Locomotion に渡す入力を作ります。硬直中は移動入力を伏せます。
	/// </summary>
	InputCommand FilterCommand(const InputCommand& command) const;

	Phase GetPhase() const { return phase_; }
	bool IsBusy() const { return phase_ != Phase::None; }

	/// <summary>技開始からの通算フレーム。入力を受けたフレームが1です。</summary>
	int GetActionFrame() const { return actionFrame_; }

	/// <summary>指定の入力に対応する技の残弾。持っていない技は0を返します。</summary>
	int GetAmmo(ActionInput input) const;

	/// <summary>指定の入力に対応する技の最大弾数。持っていない技は0を返します。</summary>
	int GetAmmoMax(ActionInput input) const;

	/// <summary>ImGuiに技の進行と残弾を出します。</summary>
	void DrawImGui();

private:
	/// <summary>入力に対応する技を出せるか調べ、出せたら true。</summary>
	bool TryStartAction(const InputCommand& command);

	/// <summary>技を1つ試します。</summary>
	bool TryStartOne(ActionInput input, bool triggered);

	/// <summary>現在の技をキャンセルできる入力が来ていれば技を終わらせ、true を返します。</summary>
	bool TryCancel(const InputCommand& command);

	/// <summary>弾を発射します。</summary>
	void FireBullet(const Context& context);

	/// <summary>弾数の自然回復を進めます。</summary>
	void UpdateReload();

	void ChangePhase(Phase next);

	static const char* GetPhaseName(Phase phase);

	const ActionTable* table_ = nullptr;

	Phase phase_ = Phase::None;
	/// <summary>現在の段階に入ってからの経過フレーム</summary>
	int phaseFrame_ = 0;
	/// <summary>技開始からの通算フレーム。キャンセル可否の判定に使う</summary>
	int actionFrame_ = 0;
	/// <summary>実行中の技の添字。-1 なら技中でない</summary>
	int currentIndex_ = -1;

	/// <summary>技ごとの残弾。table_ の添字と対応</summary>
	std::vector<int> ammo_;
	/// <summary>技ごとのリロード経過フレーム</summary>
	std::vector<int> reloadTimers_;
};
