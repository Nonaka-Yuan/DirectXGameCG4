using EwanEngine;

namespace Sandbox;

/// <summary>
/// 今のシーンの名前と、GameState に残っている「どこから来たか」「扉を通った回数」を、同じエンティティの Label に出す。
/// </summary>
public sealed class SceneInfo : Behaviour
{
    string shown = "";

    public override void Update()
    {
        string from = GameState.GetString("cameFrom", "-");
        string text = $"{Scene.Name}  (from {from}, doors {GameState.GetInt("doorsUsed")})";
        // 変わったときだけ書き換える（毎フレーム JSON を作らないように）
        if (text == shown) { return; }
        shown = text;
        Entity.SetText(text);
    }
}
