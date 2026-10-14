#pragma once
#include "EwanEngine.h"

class Player;
class Stage;

/// <summary>
/// プレイヤーを追う横スクロールのカメラ（マリオ風）。
/// </summary>
/// <remarks>
/// 「どこを映したいか（focus_）」を決めてから、実際のカメラをそこへ補間で近づける。
/// - 横: 画面中央に遊びの幅があり、その中でプレイヤーが動いてもカメラは動かない。向いている側を少し先読みする
/// - 縦: 着地したときだけ高さを合わせる（ジャンプのたびに画面が上下しないように）。
///       ただし画面の上下から出そうなときは、着地を待たずに追う
/// - ステージの外は映さない
/// </remarks>
class FollowCamera {
public:
	/// <summary>補間せず、いきなりプレイヤーの位置に合わせる（ステージ開始時）</summary>
	void Snap(EwanEngine::Camera& camera, const Player& player, const Stage& stage);

	/// <summary>
	/// 映したい位置だけプレイヤーに合わせ直す。カメラはそこへ補間で戻っていく（エディタから戻ったとき）
	/// </summary>
	void Reset(const Player& player);

	void Update(EwanEngine::Camera& camera, const Player& player, const Stage& stage);

	void DrawImGui();

private:
	/// <summary>focus_ を player に合わせて動かす（遊び・着地・先読み）</summary>
	void UpdateFocus(const Player& player);

	/// <summary>focus_ をステージの外が映らない範囲に収める</summary>
	void ClampFocus(const EwanEngine::Camera& camera, const Stage& stage);

	/// <summary>映したい位置（画面の中心）</summary>
	MyMath::Vector2 focus_ = { 0.0f, 0.0f };
	/// <summary>今の先読みの量。向きを変えたときにいきなり飛ばないよう、補間で動かす</summary>
	float lookAhead_ = 0.0f;

	/// <summary>カメラとステージ（z = 0）の距離</summary>
	float distance_ = 30.0f;
	/// <summary>横の遊びの半分の幅。プレイヤーが画面中央からこれ以上離れたらカメラが動く</summary>
	float deadZoneHalfWidth_ = 1.5f;
	/// <summary>向いている側を、これだけ先まで映す</summary>
	float lookAheadDistance_ = 3.0f;
	/// <summary>先読みが切り替わる速さ（1フレームに残りのどれだけ近づくか）</summary>
	float lookAheadRate_ = 0.04f;
	/// <summary>足元から画面中心までの高さ。大きいほどプレイヤーが画面の下に寄る</summary>
	float heightOffset_ = 5.0f;
	/// <summary>画面中心からこれ以上上にプレイヤー（足元）が行ったら、着地を待たずに追う</summary>
	float upLimit_ = 6.0f;
	/// <summary>画面中心からこれ以上下にプレイヤー（足元）が行ったら、着地を待たずに追う</summary>
	float downLimit_ = 8.0f;
	/// <summary>横の追従の速さ（1フレームに残りのどれだけ近づくか）。1 で補間なし</summary>
	float followRateX_ = 0.12f;
	/// <summary>縦の追従の速さ。横よりゆっくりにすると、着地で画面が揺れにくい</summary>
	float followRateY_ = 0.06f;
	/// <summary>奥行き（ズーム）の追従の速さ。エディタで寄った・引いたあとに戻るときに効く</summary>
	float followRateZ_ = 0.1f;
};
