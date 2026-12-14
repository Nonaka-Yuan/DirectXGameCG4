using System.Numerics;
using System.Text.Json.Nodes;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// エンティティの当たりの箱（Collider の center・size）を、ワールドの軸に沿った箱にして返す（回っていれば8つの角を囲む）。
/// ボスの頭（いちばん右）や、横の幅（z の範囲）を出すのに使う。
/// </summary>
/// <remarks>読むのは保存してある Collider の値と今の Transform（親は見ない。根のエンティティ用）。</remarks>
public static class ColliderBox
{
    /// <summary>ワールドの箱（いちばん小さい角・大きい角）。Collider が無ければ null</summary>
    public static (Vector3 Min, Vector3 Max)? World(Entity entity)
    {
        if (entity.GetComponentJson("Collider") is not string json || JsonNode.Parse(json) is not JsonObject collider) { return null; }
        Transform t = entity.Transform;
        Vector3 center = Read(collider["center"], Vector3.Zero);
        Vector3 half = Read(collider["size"], Vector3.One) * 0.5f;
        var min = new Vector3(float.MaxValue);
        var max = new Vector3(float.MinValue);
        for (int i = 0; i < 8; ++i)
        {
            var corner = new Vector3((i & 1) == 0 ? -half.X : half.X, (i & 2) == 0 ? -half.Y : half.Y, (i & 4) == 0 ? -half.Z : half.Z);
            Vector3 world = t.Position + Rotations.Rotate(t.Rotation, (center + corner) * t.Scale);
            min = Vector3.Min(min, world);
            max = Vector3.Max(max, world);
        }
        return (min, max);
    }

    /// <summary>頭の x（箱のワールドでいちばん右の所）。当たりが無ければ位置の x</summary>
    public static float FrontX(Entity entity) => World(entity) is (Vector3 _, Vector3 max) ? max.X : entity.Transform.Position.X;

    static Vector3 Read(JsonNode? node, Vector3 fallback) =>
        node is JsonArray a && a.Count >= 3
            ? new Vector3(a[0]!.GetValue<float>(), a[1]!.GetValue<float>(), a[2]!.GetValue<float>())
            : fallback;
}
