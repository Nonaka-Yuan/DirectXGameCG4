#pragma once
#include <string>

/// <summary>
/// 敵を倒すたびに上がるレベルと、それで決まる攻撃力（弾・突進のダメージ）。
/// </summary>
/// <remarks>
/// 上がり方は resources/player/level.json で決める（ImGui でもその場で変えられる）。
/// 経験値は敵の種類ごと（enemies.json の exp）。
/// ダメージ = base + (レベル - 1) × perLevel を切り捨て。perLevel を 0.5 にすれば2レベルごとに +1。
/// </remarks>
class PlayerLevel {
public:
	/// <summary>上がり方を読む。ファイルが無ければ既定値（下のメンバの初期値）</summary>
	void Load(const std::string& path);

	/// <summary>レベル1・経験値0に戻す</summary>
	void Reset();

	/// <summary>レベルを決める（経験値は0から）。やり直しでレベルを持ち越すときに使う</summary>
	void SetLevel(int level);

	/// <summary>経験値を足す。レベルが上がったら true</summary>
	bool AddExp(int exp);

	/// <summary>1フレーム進める（レベルが上がったときの光り）</summary>
	void Update();

	int GetLevel() const { return level_; }
	bool IsMaxLevel() const { return level_ >= maxLevel_; }
	int GetBulletDamage() const;
	int GetRushDamage() const;
	/// <summary>やられたときにレベル1へ戻すか</summary>
	bool ResetsOnDeath() const { return resetOnDeath_; }
	/// <summary>レベルが上がったばかりか（表示を光らせる）。0〜1 で、上がった瞬間が 1</summary>
	float GetLevelUpFlash() const;

	void DrawImGui();

private:
	int level_ = 1;
	/// <summary>今のレベルで貯めている経験値</summary>
	int exp_ = 0;
	int levelUpTimer_ = 0;

	// --- 上がり方（level.json） ---
	/// <summary>次のレベルまでに要る経験値。1 なら敵を1体倒すごとに上がる</summary>
	int expPerLevel_ = 1;
	int maxLevel_ = 9;
	int bulletDamageBase_ = 1;
	float bulletDamagePerLevel_ = 0.5f;
	int rushDamageBase_ = 3;
	float rushDamagePerLevel_ = 0.5f;
	bool resetOnDeath_ = true;

	/// <summary>レベルが上がったときに表示を光らせる長さ（フレーム）</summary>
	static constexpr int kLevelUpFlashFrames = 40;

	std::string path_;
};
