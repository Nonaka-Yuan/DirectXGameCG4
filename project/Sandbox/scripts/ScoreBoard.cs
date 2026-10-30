using EwanEngine;

namespace Sandbox;

/// <summary>
/// 点数を持って、同じエンティティの Label に出す。点数は public なので、ほかのスクリプトは JSON で足せる（Shot が足す）。
/// </summary>
public sealed class ScoreBoard : Behaviour
{
    public int score;
    /// <summary>{0} に点数が入る</summary>
    public string format = "SCORE {0}";

    int shown = -1;

    public override void Update()
    {
        // 変わったときだけ書き換える（毎フレーム JSON を作らないように）
        if (score == shown) { return; }
        shown = score;
        Entity.SetText(string.Format(format, score));
    }
}
