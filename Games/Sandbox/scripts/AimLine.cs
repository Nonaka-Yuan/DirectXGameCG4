using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 弾の予測線。向いている前へ光線を撃ち、壁（bounceLayer）で跳ね返しながら maxBounces 回まで線を引く。敵（stopLayer）に当たればそこで止まる。
/// 線は細く伸ばした箱（segmentPrefab）を並べた物で、跳ねるごとに弾と同じ色に変わる。見た目だけ（ゲームの値は持たない）。
/// </summary>
/// <remarks>
/// 撃つ人（Shooter を持つプレイヤー）に付ける。AimFacing より後に並べる（向きを変えた後の前を使う）。
/// 跳ね方は Shot.TryBounce と同じ（地面の上だけで跳ねる・弾の丸みが壁に触れる所で折り返す）。
/// 分ける壁・貫通の壁でも、真ん中の1本がふつうに跳ねるだけを引く。
/// </remarks>
public sealed class AimLine : Behaviour
{
    /// <summary>何回跳ねる所まで引くか（線の本数はこれ + 1）</summary>
    public int maxBounces = 4;
    /// <summary>線の長さの合計の上限（m）。弾が寿命までに飛ぶ距離くらい</summary>
    public float maxLength = 100.0f;
    /// <summary>自分の中心から前へ、どれだけ離して引き始めるか（Shooter の muzzle と同じ）</summary>
    public float muzzle = 0.8f;
    /// <summary>跳ね返る相手の層（Shot の bounceLayer と同じ）</summary>
    public string bounceLayer = "wall";
    /// <summary>当たったら線を止める相手の層（弾がそこで消える物）。空なら止めない</summary>
    public string stopLayer = "Enemy";
    /// <summary>弾の半径（m。Shot の bounceRadius と同じ）。壁に触れる所で折り返す</summary>
    public float bounceRadius = 0.15f;
    /// <summary>線の太さ（m）</summary>
    public float width = 0.06f;
    /// <summary>線の1本のプレハブ（細く伸ばす箱）</summary>
    public string segmentPrefab = "AimLineSegment";
    /// <summary>跳ねる前・1回・2回・3回跳ねた後の線の色（弾の色と同じ。4つ目は濃さ）。それより多く跳ねたら 3 の色</summary>
    public Vector4 color0 = new(1.0f, 0.6f, 0.15f, 0.55f);
    public Vector4 color1 = new(0.3f, 0.85f, 1.0f, 0.55f);
    public Vector4 color2 = new(0.55f, 1.0f, 0.2f, 0.55f);
    public Vector4 color3 = new(1.0f, 0.2f, 0.75f, 0.55f);

    /// <summary>出した線の名前（"," 区切り。入れ替えでも同じ物を使う。保存する）</summary>
    [SerializeField] string segmentNames = "";
    readonly List<Entity> segments = new();
    bool reported;

    public override void Update()
    {
        int count = Math.Max(maxBounces, 0) + 1;
        if (!EnsureSegments(count)) { return; }

        // --- 道を求める（点の並び） ---
        Transform me = Transform;
        Vector3 forward = me.Forward;
        forward.Y = 0.0f;
        if (forward.LengthSquared() < 1e-6f) { forward = Vector3.UnitZ; }
        forward = Vector3.Normalize(forward);
        Vector3 origin = me.Position;
        string layers = stopLayer.Length > 0 ? $"{bounceLayer},{stopLayer}" : bounceLayer;
        float left = maxLength;
        int used = 0;
        bool first = true;
        while (used < count && left > 0.0f)
        {
            Vector3 from = origin;
            Vector3 end;
            bool bounce = false;
            Vector3 normal = Vector3.Zero;
            RayHit? ray = Physics.Raycast(origin, forward, left, layers, Entity);
            if (ray is RayHit hit)
            {
                normal = new Vector3(hit.Normal.X, 0.0f, hit.Normal.Z);
                float into = normal.LengthSquared() > 1e-6f ? -Vector3.Dot(forward, Vector3.Normalize(normal)) : 0.0f;
                bool wall = ReadString(hit.Entity, "Collider", "layer") == bounceLayer && into > 1e-3f;
                // 弾の丸みが壁に触れる所（浅い角度ほど手前）。敵は中心が触れる所まで
                float stop = wall ? Math.Clamp(hit.Distance - bounceRadius / into, 0.0f, hit.Distance) : hit.Distance;
                end = origin + forward * stop;
                left -= stop;
                if (wall)
                {
                    bounce = true;
                    normal = Vector3.Normalize(normal);
                }
            }
            else
            {
                end = origin + forward * left;
                left = 0.0f;
            }
            // 最初の線は、撃つ所（muzzle）から（壁に張り付いているときは、壁までの短い線）
            if (first)
            {
                float length = Vector3.Distance(origin, end);
                from = origin + forward * Math.Min(muzzle, length);
                first = false;
            }
            Place(segments[used], from, end);
            ++used;
            if (!bounce) { break; }
            origin = end;
            forward = Vector3.Reflect(forward, normal);
        }
        // 使わなかった線は隠す
        for (int i = used; i < segments.Count; ++i) { Hide(segments[i]); }
    }

    /// <summary>線の1本を from から to まで伸ばす</summary>
    void Place(Entity segment, Vector3 from, Vector3 to)
    {
        Vector3 d = to - from;
        float length = d.Length();
        Transform t = segment.Transform;
        if (length < 1e-4f)
        {
            t.Scale = Vector3.Zero;
            segment.Transform = t;
            return;
        }
        t.Position = (from + to) * 0.5f;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(d.X, d.Z));
        t.Scale = new Vector3(width, width, length);
        segment.Transform = t;
    }

    static void Hide(Entity segment)
    {
        Transform t = segment.Transform;
        if (t.Scale == Vector3.Zero) { return; }
        t.Scale = Vector3.Zero;
        segment.Transform = t;
    }

    /// <summary>線を count 本そろえる（足りなければ出し、多ければ消す）。色は何本目かで決まるので、出したときに塗る</summary>
    bool EnsureSegments(int count)
    {
        // 入れ替えの後は、名前で前の線を拾い直す
        if (segments.Count == 0 && segmentNames.Length > 0)
        {
            foreach (string name in segmentNames.Split(','))
            {
                if (World.Find(name) is Entity found) { segments.Add(found); }
            }
        }
        segments.RemoveAll(s => !s.IsAlive);
        bool changed = false;
        while (segments.Count > count)
        {
            segments[^1].Destroy();
            segments.RemoveAt(segments.Count - 1);
            changed = true;
        }
        while (segments.Count < count)
        {
            if (World.Instantiate(segmentPrefab) is not Entity segment)
            {
                if (!reported) { Debug.LogError($"[Sandbox] AimLine: prefab \"{segmentPrefab}\" was not found"); }
                reported = true;
                return false;
            }
            segments.Add(segment);
            changed = true;
        }
        if (changed)
        {
            for (int i = 0; i < segments.Count; ++i)
            {
                Vector4 c = ColorFor(i);
                segments[i].SetComponentJson("MeshRenderer", FormattableString.Invariant($"{{\"color\":[{c.X},{c.Y},{c.Z},{c.W}]}}"));
            }
            segmentNames = string.Join(",", segments.Select(s => s.Name));
        }
        return true;
    }

    /// <summary>何回跳ねた後の線の色か</summary>
    Vector4 ColorFor(int bounced) => bounced switch
    {
        0 => color0,
        1 => color1,
        2 => color2,
        _ => color3,
    };

    static string? ReadString(Entity entity, string component, string key)
    {
        string? json = entity.GetComponentJson(component);
        return json is null ? null : System.Text.Json.Nodes.JsonNode.Parse(json)?[key]?.GetValue<string>();
    }
}
