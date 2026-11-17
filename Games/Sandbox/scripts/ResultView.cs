using EwanEngine;

namespace Sandbox;

/// <summary>
/// 結果（GameState の outcome）と点数（score）を出す（result の OutcomeLabel に付ける）。
/// </summary>
public sealed class ResultView : Behaviour
{
    /// <summary>点数を出す Label のエンティティの名前</summary>
    public string scoreLabel = "ResultScore";

    public override void Start()
    {
        string outcome = GameState.GetString("outcome");
        string text = outcome switch
        {
            "clear" => "クリア！",
            "dead" => "ゲームオーバー",
            _ => "結果なし",
        };
        Entity.SetText(text);
        // ゲームオーバーは赤く
        if (outcome == "dead") { Entity.SetComponentJson("Label", "{\"color\":[1.0,0.4,0.35,1.0]}"); }
        if (World.Find(scoreLabel) is Entity score) { score.SetText($"SCORE {GameState.GetInt("score")}"); }
    }
}
