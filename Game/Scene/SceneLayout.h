#pragma once
#include "SceneUi.h"
#include <string>

/// <summary>
/// タイトルと結果の画面に置くものの位置と絵。
/// </summary>
/// <remarks>
/// **素材のパスは全部空で始まります。** 空のあいだは白い矩形が出るので、
/// 位置と大きさだけ先に詰められます。絵ができたらパスを書けば差し替わります
/// （`Battle Debug → Scene Layout` からその場で書き換えて `Save` できます）。
///
/// 座標は HUD と同じ **1920x1080 決め打ち**です。
/// </remarks>
struct SceneLayout {
	// --- タイトル ---
	/// <summary>タイトルのロゴ</summary>
	SceneRect titleLogo{ { 460.0f, 220.0f }, { 1000.0f, 240.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f } };

	/// <summary>「なにか押してください」。メニューを開く前だけ出ます</summary>
	SceneRect titlePrompt{ { 760.0f, 760.0f }, { 400.0f, 70.0f }, "", { 1.0f, 1.0f, 1.0f, 0.85f } };

	// --- 結果 ---
	/// <summary>クリアの見出し</summary>
	SceneRect resultClear{ { 560.0f, 200.0f }, { 800.0f, 200.0f }, "", { 0.75f, 1.0f, 0.85f, 1.0f } };

	/// <summary>失敗の見出し</summary>
	SceneRect resultFailed{ { 560.0f, 200.0f }, { 800.0f, 200.0f }, "", { 1.0f, 0.75f, 0.75f, 1.0f } };

	// --- メニュー（タイトルと結果で共通の並べ方） ---
	/// <summary>1つ目の項目。2つ目以降は `menuRowOffset` ずつずれます</summary>
	SceneRect menuItem{ { 710.0f, 560.0f }, { 500.0f, 90.0f }, "", { 1.0f, 1.0f, 1.0f, 1.0f } };

	/// <summary>項目ごとのずれ。縦積みなら y だけ入れます</summary>
	MyMath::Vector2 menuRowOffset{ 0.0f, 110.0f };

	/// <summary>
	/// 選ばれている項目の色。
	/// </summary>
	/// <remarks>
	/// 絵を項目ごとに分けるまでは、**これが唯一の「どれを選んでいるか」の手がかり**です。
	/// 選んでいないほうを暗くして差を作ります。
	/// </remarks>
	MyMath::Vector4 menuSelectedColor{ 1.0f, 0.95f, 0.55f, 1.0f };
	MyMath::Vector4 menuNormalColor{ 0.55f, 0.58f, 0.70f, 0.85f };

	/// <summary>
	/// 項目ごとの絵。空なら `menuItem` の絵（＝白い矩形）を使います。
	/// </summary>
	/// <remarks>
	/// 並びは各シーンの項目の順です。
	/// タイトル: ゲームスタート / プラクティス / やめる
	/// 結果: 再プレイ / タイトルへ
	/// </remarks>
	std::string titleMenuTextures[3];
	std::string resultMenuTextures[2];

	// --- 間 ---
	/// <summary>
	/// 決着してから操作を受け付けるまでのフレーム数。
	/// </summary>
	/// <remarks>
	/// このあいだは戦場が動き続けます（爆発を見せるため）。
	/// 過ぎると**戦場が止まって**メニューが出ます。
	/// </remarks>
	int resultSettleFrames = 90;

	/// <summary>読み込み。ファイルが無ければ既定値のまま（起動はできます）</summary>
	static bool Load(SceneLayout& out, const std::string& filePath);
	static bool Save(const SceneLayout& layout, const std::string& filePath);

	void DrawImGui();
};
