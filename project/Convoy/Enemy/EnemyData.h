#pragma once
#include "EwanEngine.h"
#include <string>
#include <unordered_map>
#include <vector>

/// <summary>敵の動き方。どの動き方を使うかは種類ごとのデータ（behavior）で決める</summary>
enum class EnemyBehavior {
	/// <summary>地面を歩く。壁で折り返す（クリボー型）</summary>
	kWalker,
	/// <summary>空から近づいてきて、数発撃って去る</summary>
	kFlyer,
};

/// <summary>
/// 敵1種類分の数値。resources/enemies/enemies.json に種類名をキーにして並べる。
/// </summary>
/// <remarks>
/// 種類（"walker" など）ごとの違いはここに置き、コードに種類名で分岐を書かない。
/// 種類を増やすときは、既存の動き方なら JSON に1つ足すだけで済む。
/// 動き方ごとの項目も1つの構造体に並べてある（使わない項目は無視される）。
/// </remarks>
struct EnemyData {
	EnemyBehavior behavior = EnemyBehavior::kWalker;

	// --- 共通 ---
	/// <summary>耐久。弾1発で1減る</summary>
	int hp = 1;
	/// <summary>当たりの大きさ（半分）。見た目もこれに合わせる</summary>
	MyMath::Vector2 halfSize = { 0.9f, 0.9f };
	MyMath::Vector4 color = { 0.6f, 0.35f, 0.2f, 1.0f };
	/// <summary>プレイヤーが触れたときのダメージ</summary>
	int contactDamage = 1;

	// --- walker ---
	/// <summary>歩く速さ（1フレームあたり）</summary>
	float walkSpeed = 0.06f;
	/// <summary>足場の端で折り返すか。false ならそのまま落ちる（クリボーと同じ）</summary>
	bool turnAtEdge = false;
	float gravity = 0.02f;
	float maxFallSpeed = 0.6f;

	// --- flyer ---
	/// <summary>近づくときの速さ（1フレームあたり）</summary>
	float flySpeed = 0.25f;
	/// <summary>
	/// プレイヤーの足元からどれだけ上に留まるか。人型の弾は真横にしか飛ばないので、
	/// ジャンプの頂点で弾が届く高さ（今は足元から約 4.8）より体の下端を低くしておかないと倒せない
	/// </summary>
	float hoverHeight = 4.0f;
	/// <summary>プレイヤーから横にどれだけ離れて留まるか（来た側に留まる）</summary>
	float hoverOffsetX = 4.0f;
	/// <summary>留まっている間、プレイヤーの動きについていく速さ（1フレームに残りのどれだけ近づくか）</summary>
	float followRate = 0.04f;
	/// <summary>着いてから1発目を撃つまでのフレーム数（予備動作。避ける猶予）</summary>
	int windupFrames = 30;
	int shotCount = 3;
	/// <summary>弾と弾の間のフレーム数</summary>
	int shotInterval = 25;
	/// <summary>撃ち終わってから去り始めるまでのフレーム数</summary>
	int leaveDelay = 30;
	/// <summary>去るときの速さ（1フレームあたり）</summary>
	float leaveSpeed = 0.25f;
	/// <summary>弾の速さ（1フレームあたり）。撃った瞬間のプレイヤーの位置へまっすぐ飛ぶ</summary>
	float bulletSpeed = 0.22f;
	int bulletDamage = 1;
};

/// <summary>
/// 敵の種類名 → 数値の表。
/// </summary>
/// <remarks>
/// ファイルが無くても、"walker" と "flyer" はコードの既定値で動く。
/// JSON のキー名を打ち間違えると黙って既定値が残るので、知らないキーは出力ウィンドウに警告を出す。
/// </remarks>
class EnemyTable {
public:
	void Load(const std::string& path);

	/// <summary>無ければ nullptr</summary>
	const EnemyData* Find(const std::string& type) const;

	/// <summary>表にある種類名（エディタの選択肢に使う）</summary>
	std::vector<std::string> GetTypeNames() const;

private:
	std::unordered_map<std::string, EnemyData> table_;
};
