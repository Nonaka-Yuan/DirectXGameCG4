#pragma once
#include "ThrusterEffect.h"
#include <string>

/// <summary>
/// 機体名 → 噴射の設定。
/// </summary>
/// <remarks>
/// `ActionTable` / `AIBehaviorTable` と同じ形です。`resources/effects/&lt;機体名&gt;.json`
/// を読み、**同じ機体なら全個体で1つを共有**します。敵が10体いてもJSONは1度しか読みません。
///
/// 技表と違って**書き換え可能な参照を返します**。噴射は実行中に見ながら詰めるものなので、
/// ImGuiで触った結果をそのまま `Save` でJSONへ書き戻せるようにしてあります
/// （HUDのレイアウトと同じ流れ）。共有しているので、**触ると同じ機体の全個体に効きます**。
/// </remarks>
class ThrusterTable {
public:
	/// <summary>
	/// 設定を取得します。同じ機体名なら2回目以降はキャッシュを返します。
	/// </summary>
	/// <param name="modelName">機体名。`resources/effects/&lt;機体名&gt;.json` を読みます</param>
	/// <returns>設定。ファイルが無い場合はコードの既定値が入ったものを返します</returns>
	static ThrusterParameters* Acquire(const std::string& modelName);

	/// <summary>今の値を `resources/effects/&lt;機体名&gt;.json` へ書き出します。</summary>
	static bool Save(const std::string& modelName);

	/// <summary>キャッシュを破棄します（アプリ終了時に1度）。</summary>
	static void Finalize();

	/// <summary>
	/// 読み込み済みの機体を全部並べて調整UIを出します。
	/// </summary>
	/// <remarks>
	/// 機体ごとにツリーが増えます。`Save` は機体ごとです。
	/// </remarks>
	static void DrawImGui();

	/// <summary>JSONのパスを組み立てます（テストやツールから参照できるように公開）。</summary>
	static std::string MakeFilePath(const std::string& modelName);
};
