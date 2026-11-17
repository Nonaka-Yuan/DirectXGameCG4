using EwanEngine;

namespace Sandbox;

/// <summary>
/// ステージのルール（main の GameRule に付ける）。コインを全部取ったらクリア、StageHazard に触れたらゲームオーバー。
/// どちらも <see cref="Finish"/> を通り、点数と結果を GameState に書いて、結果の名前の出口を通る。
/// </summary>
/// <remarks>
/// 行き先と暗転の色はゲームの流れ（resources/game_flow.json の main の clear / dead の線）が決める。ここには書かない。
/// GameState の score と outcome は game_flow.json の values に宣言してある。
/// </remarks>
public sealed class StageRule : Behaviour
{
    /// <summary>点数を持っている ScoreBoard のエンティティの名前</summary>
    public string scoreBoard = "ScoreLabel";

    bool leaving;

    public override void Update()
    {
        if (leaving) { return; }
        // Collectible（コイン）が1つも残っていなければクリア
        foreach (Entity _ in World.Query("Collectible")) { return; }
        Finish("clear");
    }

    /// <summary>ステージを終える。outcome は出口の名前（clear / dead）。2回目からは何もしない</summary>
    public void Finish(string outcome)
    {
        // 暗転している間も条件は成り立ったままなので、1回だけ
        if (leaving) { return; }
        leaving = true;
        int score = World.Find(scoreBoard)?.GetComponent<ScoreBoard>()?.score ?? 0;
        GameState.SetInt("score", score);
        GameState.SetString("outcome", outcome);
        Debug.Log($"[Sandbox] stage finished: {outcome} (score {score})");
        Scene.Exit(outcome);
    }
}
