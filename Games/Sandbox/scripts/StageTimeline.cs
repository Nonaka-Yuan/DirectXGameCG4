using System.Numerics;
using System.Text.Json;
using System.Text.Json.Nodes;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// ステージの表（resources/stages/名前.stage.json）を読み、ゲームの時間で決めた時刻に、決めた物を決めた場所へ出す。
/// 表が最後まで進み、敵（Enemy）が全部いなくなったらクリア。シーンに1つ置く。
/// </summary>
/// <remarks>
/// ランダムは使わない（毎回同じ。覚えて上手くなれる）。時間はゲームの時間（スロー・ヒットストップで遅れる）。
/// 表は始まったときに1回だけ読む。書き換えたら再生し直す。
/// </remarks>
public sealed class StageTimeline : Behaviour
{
    /// <summary>表の名前（resources/stages/ の stage.json の前）</summary>
    public string stage = "";
    /// <summary>クリアで出す UI（名前）。空なら出さない</summary>
    public string clearLabel = "UIClear";

    /// <summary>始まってからの秒（入れ替えでも続きから。保存する）</summary>
    [SerializeField] float elapsed;
    /// <summary>クリアしたか（保存する）</summary>
    [SerializeField] bool cleared;

    sealed class WallEntry
    {
        public float AtSeconds;
        public required string Prefab;
        public Vector3 Position;
        public float YawDegrees;
        /// <summary>行に書いてあれば、プレハブの FallingWall の値を上書きする（書いていなければ null）</summary>
        public float? LifeSeconds;
        public Vector3? Size;
    }

    readonly List<WallEntry> walls = new();
    /// <summary>次に出す行</summary>
    int next;

    public override void Start()
    {
        walls.Clear();
        Load();
        // 入れ替えで呼ばれたときは、もう出した行を飛ばす（elapsed は保存してある）
        next = elapsed > 0.0f ? walls.Count(w => w.AtSeconds <= elapsed) : 0;
    }

    public override void Update()
    {
        elapsed += Time.DeltaTime;
        while (next < walls.Count && walls[next].AtSeconds <= elapsed)
        {
            Spawn(walls[next]);
            ++next;
        }

        if (cleared || next < walls.Count) { return; }
        // ボスは数えない（ボスを倒したらクリアにするかは、まだ決めていない）
        if (World.Query("Enemy").Any(e => !e.Has("Boss"))) { return; }
        cleared = true;
        Debug.Log($"[Sandbox] StageTimeline: {stage} cleared at {elapsed:F2} s");
        if (clearLabel.Length == 0) { return; }
        if (World.Find(clearLabel) is Entity label) { label.ShowUI(); }
        else { Debug.LogError($"[Sandbox] StageTimeline: clear label \"{clearLabel}\" was not found"); }
    }

    void Spawn(WallEntry w)
    {
        Quaternion rotation = Rotations.AxisAngle(Vector3.UnitY, w.YawDegrees * (MathF.PI / 180.0f));
        if (World.Instantiate(w.Prefab, w.Position, rotation) is not Entity entity)
        {
            Debug.LogError($"[Sandbox] StageTimeline: prefab \"{w.Prefab}\" was not found ({stage} at {w.AtSeconds} s)");
            return;
        }
        // 行ごとの上書き（書いたキーだけ）
        var values = new JsonObject();
        if (w.LifeSeconds is float life) { values["lifeSeconds"] = life; }
        if (w.Size is Vector3 size) { values["size"] = new JsonArray(size.X, size.Y, size.Z); }
        if (values.Count > 0) { entity.SetComponentJson("FallingWall", values.ToJsonString()); }
    }

    // ---- 表を読む（JsonNode で読む。自分のクラスへ JsonSerializer で読まない: 入れ替えで古いコードを捨てられなくなる） ----

    static readonly string[] kTopKeys = [ "walls" ];
    static readonly string[] kWallKeys = [ "atSeconds", "prefab", "position", "yawDegrees", "lifeSeconds", "size" ];

    void Load()
    {
        string path = $"resources/stages/{stage}.stage.json";
        if (stage.Length == 0 || !File.Exists(path))
        {
            Debug.LogError($"[Sandbox] StageTimeline: {path} was not found");
            return;
        }
        try
        {
            if (JsonNode.Parse(File.ReadAllText(path)) is not JsonObject root) { throw new FormatException("the top must be an object"); }
            CheckKeys(root, kTopKeys, path);
            if (root["walls"] is JsonArray list)
            {
                for (int i = 0; i < list.Count; ++i)
                {
                    if (list[i] is not JsonObject row) { throw new FormatException($"walls[{i}] must be an object"); }
                    CheckKeys(row, kWallKeys, $"{path} walls[{i}]");
                    walls.Add(new WallEntry
                    {
                        AtSeconds = Required(row, "atSeconds", i).GetValue<float>(),
                        Prefab = Required(row, "prefab", i).GetValue<string>(),
                        Position = ReadVector3(Required(row, "position", i)),
                        YawDegrees = row["yawDegrees"]?.GetValue<float>() ?? 0.0f,
                        LifeSeconds = row["lifeSeconds"]?.GetValue<float>(),
                        Size = row["size"] is JsonNode s ? ReadVector3(s) : null,
                    });
                }
            }
            // 時刻の順に並べる（同じ時刻なら書いた順。List.Sort は同じ値の順を保たないので OrderBy）
            List<WallEntry> sorted = walls.OrderBy(w => w.AtSeconds).ToList();
            walls.Clear();
            walls.AddRange(sorted);
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or FormatException)
        {
            walls.Clear();
            Debug.LogError($"[Sandbox] StageTimeline: {path}: {ex.Message}");
        }
    }

    /// <summary>知らないキーは問題として報告する（打ち間違いが黙って既定値にならないように）</summary>
    static void CheckKeys(JsonObject obj, string[] known, string where)
    {
        foreach (var (key, _) in obj)
        {
            if (!known.Contains(key)) { Debug.LogError($"[Sandbox] StageTimeline: {where}: unknown key \"{key}\""); }
        }
    }

    static JsonNode Required(JsonObject row, string key, int index) =>
        row[key] ?? throw new FormatException($"walls[{index}] needs \"{key}\"");

    static Vector3 ReadVector3(JsonNode node)
    {
        if (node is not JsonArray a || a.Count != 3) { throw new FormatException($"{node.ToJsonString()} must be [x, y, z]"); }
        return new Vector3(a[0]!.GetValue<float>(), a[1]!.GetValue<float>(), a[2]!.GetValue<float>());
    }
}
