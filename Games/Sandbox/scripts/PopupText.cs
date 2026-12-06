using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 3D の点に出て、上へ浮きながら薄くなって消える文字（ダメージ・跳ねた強さ）。出すのは <see cref="Spawn"/>。
/// </summary>
/// <remarks>
/// プレハブ（resources/prefabs/DamageText.json・BounceText.json）の UIRect は worldAnchor（エンジンが 3D の点を画面へ写す）。
/// ここで動かすのは UIRect の position（画素のずれ）と opacity だけ。見た目だけで、ゲームの値は持たない。
/// </remarks>
public sealed class PopupText : Behaviour
{
    /// <summary>消えるまでに上へ浮く量（基準 1920x1080 の画素）</summary>
    public float risePixels = 50.0f;
    /// <summary>出てから消えるまで（秒）</summary>
    public float lifeSeconds = 0.7f;
    /// <summary>最後のこれだけの秒で薄くなる</summary>
    public float fadeSeconds = 0.25f;

    /// <summary>出てからの秒（入れ替えでも続きから）</summary>
    [SerializeField] float age;
    /// <summary>出たときの position（浮く前）</summary>
    [SerializeField] Vector2 start;
    [SerializeField] bool started;

    public override void Update()
    {
        if (!started)
        {
            start = ReadPosition();
            started = true;
        }
        age += Time.DeltaTime;
        if (age >= lifeSeconds)
        {
            Entity.Destroy();
            return;
        }
        // 初めに速く、だんだんゆっくり浮く
        float t = age / lifeSeconds;
        float rise = risePixels * (1.0f - (1.0f - t) * (1.0f - t));
        float opacity = fadeSeconds > 0.0f ? Math.Clamp((lifeSeconds - age) / fadeSeconds, 0.0f, 1.0f) : 1.0f;
        Entity.SetComponentJson("UIRect", FormattableString.Invariant(
            $"{{\"position\":[{start.X},{start.Y - rise}],\"opacity\":{opacity}}}"));
    }

    Vector2 ReadPosition()
    {
        string? json = Entity.GetComponentJson("UIRect");
        if (json is null || System.Text.Json.Nodes.JsonNode.Parse(json)?["position"] is not System.Text.Json.Nodes.JsonArray a || a.Count < 2) { return Vector2.Zero; }
        return new Vector2(a[0]!.GetValue<float>(), a[1]!.GetValue<float>());
    }

    /// <summary>
    /// プレハブの文字を 3D の点に出す。offset は画面の画素のずれ（右・下が正）。color を渡せば Label の色を替える。
    /// プレハブの名前が空なら何もしない（null）。
    /// </summary>
    public static Entity? Spawn(World world, string prefab, Vector3 point, string text, Vector2 offset, Vector4? color = null)
    {
        if (prefab.Length == 0) { return null; }
        if (world.Instantiate(prefab) is not Entity popup)
        {
            Debug.LogError($"[Sandbox] PopupText: prefab \"{prefab}\" was not found");
            return null;
        }
        popup.SetComponentJson("UIRect", FormattableString.Invariant(
            $"{{\"worldAnchor\":true,\"worldPoint\":[{point.X},{point.Y},{point.Z}],\"position\":[{offset.X},{offset.Y}]}}"));
        popup.SetText(text);
        if (color is Vector4 c)
        {
            popup.SetComponentJson("Label", FormattableString.Invariant($"{{\"color\":[{c.X},{c.Y},{c.Z},{c.W}]}}"));
        }
        return popup;
    }
}
