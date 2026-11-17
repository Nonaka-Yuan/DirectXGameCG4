using EwanEngine;

namespace Sandbox;

/// <summary>
/// 触れるとゲームオーバーになる物（main の Hazard）。Collider の hits に "Player" を書いておく。
/// 自分では出口を通らず、StageRule に「dead」で終えてもらう（ルールを1か所に集める）。
/// </summary>
public sealed class StageHazard : Behaviour
{
    /// <summary>StageRule が付いているエンティティの名前</summary>
    public string rule = "GameRule";

    public override void OnHitEnter(Hit hit)
    {
        World.Find(rule)?.GetComponent<StageRule>()?.Finish("dead");
    }
}
