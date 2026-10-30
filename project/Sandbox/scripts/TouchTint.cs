using System.Globalization;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 同じエンティティの Collider が何かに触れている間、MeshRenderer の色を変える。当たり判定を目で確かめるための部品です。
/// </summary>
/// <remarks>
/// 当たり始め・離れたをログにも出します。触れている数を数えて、0 になったら元の色に戻します。
/// </remarks>
public sealed class TouchTint : Behaviour
{
    public float r = 0.3f;
    public float g = 0.85f;
    public float b = 0.95f;

    string? originalColor;
    int touching;

    public override void OnHitEnter(Hit hit)
    {
        ++touching;
        Debug.Log($"[Sandbox] {Entity.Name} touched {hit.Other.Name} (depth {hit.Depth:0.000})");
        Apply();
    }

    public override void OnHitExit(Hit hit)
    {
        touching = Math.Max(0, touching - 1);
        Debug.Log($"[Sandbox] {Entity.Name} left {hit.Other.Name}");
        Apply();
    }

    void Apply()
    {
        // 最初に色を変える前の値を覚えておく（JSON の "color" の配列をそのまま）
        if (originalColor is null)
        {
            string? json = Entity.GetComponentJson("MeshRenderer");
            if (json is null) { return; }
            var node = System.Text.Json.Nodes.JsonNode.Parse(json);
            originalColor = node?["color"]?.ToJsonString() ?? "[1,1,1,1]";
        }
        string color = touching > 0
            ? string.Create(CultureInfo.InvariantCulture, $"[{r},{g},{b},1]")
            : originalColor;
        Entity.SetComponentJson("MeshRenderer", $"{{\"color\":{color}}}");
    }
}
