#pragma once
#include <string>

/// 操作の流れの自動テスト。台本（resources/tests/*.json）を、エンジンの中でフレームごとに進めます。
///
/// <code>
/// { "steps": [
///     { "do": "entity.set", "args": { "name": "Box", "component": "Transform", "value": { "position": [0, 0.5, 0] } } },
///     { "wait": 0.0333 },
///     { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
///     { "wait": 0.1667 },
///     { "expect": "entity.get", "args": { "name": "Coin" }, "error": true },
///     { "expect": "entity.get", "args": { "name": "ScoreLabel" }, "at": "components.Label.text", "equals": "SCORE 1" }
/// ] }
/// </code>
///
/// - 命令は窓口（RemoteConsole）の登録表と同じ。パイプは通さず、その場で呼ぶ（`RemoteConsole::Invoke`）。
/// - **テストの間は、1回の描画に更新をちょうど1回**にする（`wait` は秒で、いちばん近い更新の回数に直す。機械の速さで結果が変わらない）。
/// - 台本ごとにシーンを読み直してから始める（`"scene"` があればそのシーンを開く）。
/// - 説明は docs/design/tests.md。

namespace EwanEngine::TestRunner {

	/// <summary>台本のファイルか、台本の入ったフォルダ（中の *.json を名前順に全部）を読む。読めなければ false（問題として報告）</summary>
	bool Load(const std::string& path);

	/// <summary>フレームの頭（窓口の命令の後・ゲームの更新の前）で毎回呼ぶ。台本を進める</summary>
	void Tick();

	bool IsRunning();
	bool IsFinished();

	/// <summary>結果を logs/test.json とログに書き、終了コード（全部通れば 0、落ちたら 1）を返す</summary>
	int Report();
}
