#pragma once
#include "Game/Action/ActionTable.h"
#include "AIDirector.h"
#include <string>
#include <vector>

/// <summary>
/// AIが選べる行動。
/// </summary>
/// <remarks>
/// すべて InputCommand で表現できるものだけです。
/// 「AIだから座標を直接動かす」を1つでも許すと、プレイヤーと敵の挙動が乖離して
/// 調整が効かなくなります。新しい行動を足すときもこの制約を守ってください。
/// </remarks>
enum class AIAction {
	Wait,      ///< 何もしない
	Approach,  ///< 対象へ寄る
	Retreat,   ///< 対象から離れる
	Strafe,    ///< 対象を中心に横へ回り込む
	Step,      ///< ステップ（方向つき）
	BoostDash, ///< ブーストダッシュ（方向つき）
	Shot,      ///< メイン射撃
	Melee,     ///< 格闘（突進して斬りかかる）
};

/// <summary>行動テーブルの1項目</summary>
struct AIActionEntry {
	AIAction action = AIAction::Wait;

	/// <summary>抽選の重み。大きいほど選ばれやすい</summary>
	int weight = 10;

	/// <summary>選ばれてから次の抽選までのフレーム数。短すぎると挙動がちらつく</summary>
	int durationFrames = 30;

	/// <summary>この行動に必要な攻撃権。不要なら false</summary>
	bool requiresToken = false;
	AIDirector::AttackType tokenType = AIDirector::AttackType::Ranged;
};

/// <summary>距離帯1つ分</summary>
struct AIZone {
	std::string name;

	/// <summary>この距離までをこの帯とみなす。近い順に並べて使います</summary>
	float maxDistance = 0.0f;

	std::vector<AIActionEntry> actions;
};

/// <summary>
/// 距離帯ごとの行動テーブル。機体ごとに1つを全個体で共有します。
/// </summary>
/// <remarks>
/// ビヘイビアツリーは1v多数だとオーバースペックです。
/// 「距離帯 × 重み付き抽選」で十分に機能し、調整もJSONの数値だけで完結します。
/// </remarks>
class AIBehaviorTable {
public:
	/// <summary>
	/// 行動テーブルを取得します。resources/ai/&lt;name&gt;.json を読みます。
	/// </summary>
	/// <remarks>ファイルが無い場合は組み込みの既定値を返します（起動はできます）。</remarks>
	static const AIBehaviorTable* Acquire(const std::string& name);

	static void Finalize();

	/// <summary>距離に対応する帯を返します。見つからなければ最後の帯。</summary>
	const AIZone& SelectZone(float distance) const;

	size_t GetZoneCount() const { return zones_.size(); }
	const AIZone& GetZone(size_t index) const { return zones_[index]; }

private:
	void Load(const std::string& filePath);
	void FillDefault();

	/// <summary>近い順に並んだ距離帯</summary>
	std::vector<AIZone> zones_;
};

/// <summary>
/// AI表と技表の噛み合いを検査します。
/// </summary>
/// <remarks>
/// **2つのJSONは別々に読まれるので、片方だけ見ていても矛盾に気づけません。**
/// 「格闘を選べる距離」と「突進が実際に届く距離」がズレていると、
/// 遠くから突っ込んで空を斬る敵ができあがります（実際に Glaze がそうなっていました）。
///
/// エラーにはしません。**遊べなくなるわけではない**ので、警告を出して起動は通します。
///
/// 検査するのは「AI表が選ぶ距離 ＞ 技が届く距離」だけです。
/// 逆（届くのに選ばない）は調整の意図でありうるので触りません。
/// </remarks>
/// <param name="label">警告に出す名前（機体IDを渡す想定）</param>
/// <returns>見つかった噛み合わない帯の数。0なら問題なし</returns>
int ValidateAIAgainstActions(const AIBehaviorTable& ai, const ActionTable& actions,
	const std::string& label);
