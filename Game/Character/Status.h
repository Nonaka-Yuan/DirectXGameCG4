#pragma once
#include "Game/Battle/HitInfo.h"

/// <summary>
/// 機体の耐久・ダウン値・ダメージ補正を持つクラス。
/// </summary>
/// <remarks>
/// EXVSの「ダウン値」は、1回のコンボで与えられる被害の上限を決める仕組みです。
/// ヒットごとに加算し、上限に達したら何を当てても強制ダウンして相手が逃げられます。
/// 1v多数では、これがそのまま「囲まれてハメ殺されない」ための保護装置として効きます。
///
/// ダメージ補正も同じ役割で、コンボが伸びるほど1発あたりの威力が落ちます。
/// どちらも後から足すとダメージ設計を全部やり直すことになるので、最初から入れています。
///
/// このクラスは描画にも入力にも依存しません。挙動の検証をゲーム起動なしで回せます。
/// </remarks>
class Status {
public:
	/// <summary>調整値</summary>
	struct Parameters {
		float maxHp = 1200.0f;

		/// <summary>これに達すると強制ダウン</summary>
		float downValueLimit = 5.0f;

		/// <summary>最後に被弾してからダウン値が抜け始めるまでのフレーム数</summary>
		int downValueKeepFrames = 90;

		/// <summary>ダウン値が抜けきるまでのフレーム数（上記の経過後）</summary>
		int downValueRecoverFrames = 60;

		/// <summary>ヒット1回ごとに減る補正率</summary>
		float damageCorrectionStep = 0.08f;

		/// <summary>補正率の下限。これ以下には落ちない</summary>
		float minDamageCorrection = 0.4f;

		/// <summary>ダウンから起き上がった後の無敵フレーム</summary>
		int invincibleFramesAfterDown = 60;

		/// <summary>
		/// 同一フレームに受け付けるヒット数の上限。
		/// </summary>
		/// <remarks>
		/// 多数の敵に囲まれると同じフレームに複数の弾が刺さります。
		/// 制限しないと一瞬で溶けて理不尽になるので、最初から蓋をしておきます。
		/// </remarks>
		int maxHitsPerFrame = 1;
	};

	/// <summary>1回の被弾の結果</summary>
	struct HitResult {
		/// <summary>実際に受け付けられたか（無敵・撃破済み・同フレーム上限で弾かれると false）</summary>
		bool accepted = false;
		/// <summary>補正後の実ダメージ</summary>
		float appliedDamage = 0.0f;
		/// <summary>この被弾で強制ダウンになったか</summary>
		bool causedDown = false;
		/// <summary>この被弾で撃破されたか</summary>
		bool causedDefeat = false;
	};

	void Initialize();

	/// <summary>毎フレームの経過処理（無敵・ダウン値の回復・同フレームカウンタのリセット）。</summary>
	void Update();

	/// <summary>
	/// 被弾を適用します。
	/// </summary>
	/// <param name="hit">技側が指定するダメージ・ダウン値・反応</param>
	/// <returns>受け付けたかどうかと、その結果</returns>
	HitResult ApplyHit(const HitInfo& hit);

	/// <summary>ダウンから起き上がったことを通知します（無敵を張るため）。</summary>
	void OnStandUp();

	/// <summary>
	/// HPが減らなくなります（練習用の的）。
	/// </summary>
	/// <remarks>
	/// **「当たらない」ではありません。** 火花もよろけもダウンも今までどおり出て、
	/// ダウン値も補正も溜まります。減らないのはHPだけです。
	/// 技の当たり方や連撃の繋がりを、倒してしまわずに確かめるためのものです。
	///
	/// 無敵（`invincibleFrames_`）とは別物なので混ぜないでください。
	/// あちらは「ヒットそのものを受け付けない」で、こちらは「受け付けるが削れない」です。
	///
	/// **`Initialize` で倒れます。** つまり出撃（`Character::Revive`）のたびに消えるので、
	/// 立てるのは**出撃した後**にしてください。プールの枠は使い回されるので、
	/// ここが残ると練習で的にした個体が、次の戦闘で削れない敵として出てきます。
	/// </remarks>
	void SetInvulnerable(bool invulnerable) { isInvulnerable_ = invulnerable; }
	bool IsInvulnerable() const { return isInvulnerable_; }

	// --- 状態の取得 ---
	float GetHp() const { return hp_; }
	float GetHpRate() const { return hp_ / parameters_.maxHp; }
	float GetDownValue() const { return downValue_; }
	float GetDownValueRate() const { return downValue_ / parameters_.downValueLimit; }
	float GetDamageCorrection() const { return damageCorrection_; }
	bool IsDefeated() const { return hp_ <= 0.0f; }
	bool IsInvincible() const { return invincibleFrames_ > 0; }

	/// <summary>今このフレームに被弾を受け付けられるか。</summary>
	bool IsHittable() const;

	Parameters& GetParameters() { return parameters_; }

	/// <summary>ImGuiに状態と調整UIを出します。</summary>
	void DrawImGui();

private:
	Parameters parameters_;

	float hp_ = 0.0f;

	/// <summary>累計ダウン値。上限に達すると強制ダウン</summary>
	float downValue_ = 0.0f;

	/// <summary>最後に被弾してからの経過フレーム</summary>
	int framesSinceLastHit_ = 0;

	/// <summary>現在のダメージ補正率（1.0で等倍）</summary>
	float damageCorrection_ = 1.0f;

	/// <summary>HPが減らない的か（練習用）。ヒットそのものは通ります</summary>
	bool isInvulnerable_ = false;

	int invincibleFrames_ = 0;

	/// <summary>このフレームに受け付けたヒット数</summary>
	int hitsThisFrame_ = 0;
};
