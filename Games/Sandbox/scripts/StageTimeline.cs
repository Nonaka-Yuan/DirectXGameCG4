using System.Numerics;
using System.Text.Json;
using System.Text.Json.Nodes;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// ステージの表（resources/stages/名前.stage.json）を読み、壁を出す。出し方は2つ（1つの表に両方書いてもよい）。
/// <list type="bullet">
/// <item><c>walls</c>: ゲームの時間で決めた時刻に、決めた物を決めた場所（ワールドの位置）へ出す。</item>
/// <item><c>sets</c>: 壁と雑魚のセット（resources/stages/wall_sets.json に名前で書いたプリセット）を、書いた順に時間で出す。
/// i 番目は setsStartSeconds + i × setIntervalSeconds に出す（前のセットの壁が残っていても出す）。
/// 置く場所: プリセットの dx はセットの中の並び（見本の自機の位置が 0）。セットはボスのかなり先に出し、
/// いちばん左の壁の左端に、その壁が消えるときちょうどボスの頭（当たりの箱の右端）が届く所へ置く
/// （基準の x ＝ 出したときのボスの頭 ＋ ボスの速さ × 壁が出てから消えるまでの秒 − いちばん左の壁の左端の dx）。
/// ボスの速さは Boss.speedPerSecond、壁の秒と大きさは FallingWall から読むので、変えても合ったまま。ボスが居ない・倒れたら、残りのセットは出さずに表を終える。</item>
/// </list>
/// 表が最後まで進み、敵（Enemy。ボスは数えない）が全部いなくなったらクリア。シーンに1つ置く。
/// </summary>
/// <remarks>
/// ランダムは使わない（毎回同じ。覚えて上手くなれる）。時間はゲームの時間（スロー・ヒットストップで遅れる）。
/// 表とプリセットは始まったときに1回だけ読む。書き換えたら再生し直す。
/// </remarks>
public sealed class StageTimeline : Behaviour
{
    /// <summary>表の名前（resources/stages/ の stage.json の前）</summary>
    public string stage = "";
    /// <summary>クリアで出す UI（名前）。空なら出さない</summary>
    public string clearLabel = "UIClear";
    /// <summary>ボス（名前）。セットの置き場所はこの頭と速さから決める。居ない・倒れたら残りのセットは出さない</summary>
    public string boss = "Boss";

    /// <summary>始まってからの秒（入れ替えでも続きから。保存する）</summary>
    [SerializeField] float elapsed;
    /// <summary>クリアしたか（保存する）</summary>
    [SerializeField] bool cleared;
    /// <summary>次に出すセット（sets の何番目。保存する）</summary>
    [SerializeField] int nextSet;
    /// <summary>最後に出したセットの壁の名前（, で区切る。確かめる用。保存する）</summary>
    [SerializeField] string setWalls = "";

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

    /// <summary>プリセットの壁1枚。x はセットの基準（見本の自機の位置）からの差、z はワールドの値</summary>
    sealed class SetWall
    {
        public required string Prefab;
        public float Dx;
        public float Z;
        public float YawDegrees;
    }

    /// <summary>プリセットの雑魚1体。x はセットの基準からの差、z はワールドの値。高さはプレハブのまま</summary>
    sealed class SetEnemy
    {
        public required string Prefab;
        public float Dx;
        public float Z;
    }

    sealed class WallSet
    {
        public required string Name;
        /// <summary>書いてあれば、壁の FallingWall.lifeSeconds を上書きする</summary>
        public float? LifeSeconds;
        public readonly List<SetWall> Walls = new();
        public readonly List<SetEnemy> Enemies = new();
    }

    readonly List<WallEntry> walls = new();
    /// <summary>次に出す行</summary>
    int next;
    /// <summary>表の sets を、プリセットに置き換えた物（書いた順）</summary>
    readonly List<WallSet> sets = new();
    /// <summary>最初のセットを出してよい時刻（秒）</summary>
    float setsStartSeconds;
    /// <summary>セットを出す間（秒）</summary>
    float setIntervalSeconds = 10.0f;

    public override void Start()
    {
        walls.Clear();
        sets.Clear();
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
        UpdateSets();

        if (cleared || next < walls.Count || nextSet < sets.Count) { return; }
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
        if (Place(w.Prefab, w.Position, w.YawDegrees) is not Entity entity) { return; }
        // 行ごとの上書き（書いたキーだけ）
        var values = new JsonObject();
        if (w.LifeSeconds is float life) { values["lifeSeconds"] = life; }
        if (w.Size is Vector3 size) { values["size"] = new JsonArray(size.X, size.Y, size.Z); }
        if (values.Count > 0) { entity.SetComponentJson("FallingWall", values.ToJsonString()); }
    }

    Entity? Place(string prefab, Vector3 position, float yawDegrees)
    {
        Quaternion rotation = Rotations.AxisAngle(Vector3.UnitY, yawDegrees * (MathF.PI / 180.0f));
        if (World.Instantiate(prefab, position, rotation) is Entity entity) { return entity; }
        Debug.LogError($"[Sandbox] StageTimeline: prefab \"{prefab}\" was not found ({stage} at {elapsed:F2} s)");
        return null;
    }

    // ---- セット ----

    void UpdateSets()
    {
        if (nextSet >= sets.Count) { return; }
        // 出すのは時間だけで決める（i 番目は setsStartSeconds + i × setIntervalSeconds）
        if (elapsed < setsStartSeconds + nextSet * setIntervalSeconds) { return; }

        if (BossEntity() is not Entity bossEntity)
        {
            Debug.Log($"[Sandbox] StageTimeline: {boss} is gone, the remaining {sets.Count - nextSet} set(s) are skipped at {elapsed:F2} s");
            nextSet = sets.Count;
            return;
        }
        WallSet set = sets[nextSet];
        float bossX = bossEntity.Transform.Position.X;

        // 壁を先に出し（置く x はあとで決める）、寿命の上書きをしてから、置き場所を決めて動かす
        var placed = new List<(Entity Entity, SetWall Wall)>();
        foreach (SetWall w in set.Walls)
        {
            if (Place(w.Prefab, new Vector3(bossX + w.Dx, 0.0f, w.Z), w.YawDegrees) is not Entity entity) { continue; }
            if (set.LifeSeconds is float life) { entity.SetComponentJson("FallingWall", new JsonObject { ["lifeSeconds"] = life }.ToJsonString()); }
            placed.Add((entity, w));
        }
        float anchor = Anchor(placed, bossEntity, out float meetSeconds);
        foreach ((Entity entity, SetWall w) in placed)
        {
            Transform t = entity.Transform;
            t.Position = new Vector3(anchor + w.Dx, t.Position.Y, t.Position.Z);
            entity.Transform = t;
        }
        setWalls = string.Join(',', placed.Select(p => p.Entity.Name));
        foreach (SetEnemy e in set.Enemies) { PlaceEnemy(e, anchor); }
        Debug.Log($"[Sandbox] StageTimeline: set {nextSet} \"{set.Name}\" at x {anchor:F1} (boss x {bossX:F1}, {anchor - bossX:F1} m ahead; the boss reaches its left wall in {meetSeconds:F1} s) at {elapsed:F2} s");
        ++nextSet;
    }

    /// <summary>
    /// セットの基準の x。いちばん左の壁の左端に、その壁が消えるときボスの頭が届く所。
    /// meetSeconds は、そこにボスが届くまでの秒（＝いちばん左の壁が出てから消えるまで）。壁が無ければボスの頭の所
    /// </summary>
    float Anchor(List<(Entity Entity, SetWall Wall)> placed, Entity bossEntity, out float meetSeconds)
    {
        float leftEdge = float.MaxValue;
        meetSeconds = 0.0f;
        foreach ((Entity entity, SetWall w) in placed)
        {
            if (entity.GetComponent<FallingWall>() is not FallingWall wall)
            {
                Debug.LogError($"[Sandbox] StageTimeline: {entity.Name} has no FallingWall (the set's place comes from its size and seconds)");
                continue;
            }
            float left = w.Dx - wall.HalfExtentX(w.YawDegrees);
            if (left < leftEdge)
            {
                leftEdge = left;
                meetSeconds = wall.TotalSeconds;
            }
        }
        float front = BossFront(bossEntity);
        if (leftEdge == float.MaxValue) { return front; }
        float speed = bossEntity.GetComponent<Boss>()?.speedPerSecond ?? 0.0f;
        return front + speed * meetSeconds - leftEdge;
    }

    /// <summary>ボスの頭の x（当たりの箱の、ワールドでいちばん右の所）。当たりが無ければ真ん中の x</summary>
    static float BossFront(Entity b)
    {
        Transform t = b.Transform;
        if (b.GetComponentJson("Collider") is not string json || JsonNode.Parse(json) is not JsonObject collider) { return t.Position.X; }
        Vector3 center = collider["center"] is JsonNode c ? ReadVector3(c) : Vector3.Zero;
        Vector3 half = (collider["size"] is JsonNode s ? ReadVector3(s) : Vector3.One) * 0.5f;
        float front = float.MinValue;
        for (int i = 0; i < 8; ++i)
        {
            var corner = new Vector3((i & 1) == 0 ? -half.X : half.X, (i & 2) == 0 ? -half.Y : half.Y, (i & 4) == 0 ? -half.Z : half.Z);
            Vector3 local = (center + corner) * t.Scale;
            front = MathF.Max(front, t.Position.X + Rotations.Rotate(t.Rotation, local).X);
        }
        return front;
    }

    void PlaceEnemy(SetEnemy e, float anchor)
    {
        if (World.Instantiate(e.Prefab) is not Entity entity)
        {
            Debug.LogError($"[Sandbox] StageTimeline: prefab \"{e.Prefab}\" was not found ({stage} at {elapsed:F2} s)");
            return;
        }
        Transform t = entity.Transform;
        t.Position = new Vector3(anchor + e.Dx, t.Position.Y, e.Z);
        entity.Transform = t;
    }

    /// <summary>ボス。居ない・倒れたときは null</summary>
    Entity? BossEntity()
    {
        if (boss.Length == 0 || World.Find(boss) is not Entity b) { return null; }
        if (b.GetComponent<Enemy>() is Enemy enemy && enemy.IsDead) { return null; }
        return b;
    }

    // ---- 表を読む（JsonNode で読む。自分のクラスへ JsonSerializer で読まない: 入れ替えで古いコードを捨てられなくなる） ----

    const string kSetsPath = "resources/stages/wall_sets.json";
    static readonly string[] kTopKeys = [ "walls", "sets", "setsStartSeconds", "setIntervalSeconds" ];
    static readonly string[] kWallKeys = [ "atSeconds", "prefab", "position", "yawDegrees", "lifeSeconds", "size" ];
    static readonly string[] kPresetKeys = [ "description", "lifeSeconds", "walls", "enemies" ];
    static readonly string[] kSetWallKeys = [ "prefab", "dx", "z", "yawDegrees" ];
    static readonly string[] kSetEnemyKeys = [ "prefab", "dx", "z" ];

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
                    string where = $"walls[{i}]";
                    CheckKeys(row, kWallKeys, $"{path} {where}");
                    walls.Add(new WallEntry
                    {
                        AtSeconds = Required(row, "atSeconds", where).GetValue<float>(),
                        Prefab = Required(row, "prefab", where).GetValue<string>(),
                        Position = ReadVector3(Required(row, "position", where)),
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

            setsStartSeconds = root["setsStartSeconds"]?.GetValue<float>() ?? 0.0f;
            setIntervalSeconds = root["setIntervalSeconds"]?.GetValue<float>() ?? 10.0f;
            if (setIntervalSeconds <= 0.0f) { throw new FormatException($"\"setIntervalSeconds\" must be more than 0 (now {setIntervalSeconds})"); }
            if (root["sets"] is JsonNode order)
            {
                if (order is not JsonArray names) { throw new FormatException("\"sets\" must be a list of preset names"); }
                LoadSets(names);
            }
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or FormatException)
        {
            walls.Clear();
            sets.Clear();
            Debug.LogError($"[Sandbox] StageTimeline: {path}: {ex.Message}");
        }
    }

    /// <summary>表の sets（名前の並び）を、wall_sets.json のプリセットに置き換える。知らない名前は問題として報告して飛ばす</summary>
    void LoadSets(JsonArray order)
    {
        if (!File.Exists(kSetsPath)) { throw new FormatException($"{kSetsPath} was not found"); }
        if (JsonNode.Parse(File.ReadAllText(kSetsPath)) is not JsonObject root) { throw new FormatException($"{kSetsPath}: the top must be an object"); }
        CheckKeys(root, [ "sets" ], kSetsPath);
        if (root["sets"] is not JsonObject presets) { throw new FormatException($"{kSetsPath}: \"sets\" must be an object (name to preset)"); }

        foreach (JsonNode? item in order)
        {
            string name = item?.GetValue<string>() ?? "";
            if (presets[name] is not JsonObject preset)
            {
                Debug.LogError($"[Sandbox] StageTimeline: {stage}: the set \"{name}\" is not in {kSetsPath}");
                continue;
            }
            string where = $"{kSetsPath} sets.{name}";
            CheckKeys(preset, kPresetKeys, where);
            var set = new WallSet
            {
                Name = name,
                LifeSeconds = preset["lifeSeconds"]?.GetValue<float>(),
            };
            if (Required(preset, "walls", where) is not JsonArray list) { throw new FormatException($"{where}: \"walls\" must be a list"); }
            for (int i = 0; i < list.Count; ++i)
            {
                string at = $"{where}.walls[{i}]";
                if (list[i] is not JsonObject row) { throw new FormatException($"{at} must be an object"); }
                CheckKeys(row, kSetWallKeys, at);
                set.Walls.Add(new SetWall
                {
                    Prefab = Required(row, "prefab", at).GetValue<string>(),
                    Dx = Required(row, "dx", at).GetValue<float>(),
                    Z = Required(row, "z", at).GetValue<float>(),
                    YawDegrees = row["yawDegrees"]?.GetValue<float>() ?? 0.0f,
                });
            }
            if (preset["enemies"] is JsonNode enemiesNode)
            {
                if (enemiesNode is not JsonArray enemies) { throw new FormatException($"{where}: \"enemies\" must be a list"); }
                for (int i = 0; i < enemies.Count; ++i)
                {
                    string at = $"{where}.enemies[{i}]";
                    if (enemies[i] is not JsonObject row) { throw new FormatException($"{at} must be an object"); }
                    CheckKeys(row, kSetEnemyKeys, at);
                    set.Enemies.Add(new SetEnemy
                    {
                        Prefab = Required(row, "prefab", at).GetValue<string>(),
                        Dx = Required(row, "dx", at).GetValue<float>(),
                        Z = Required(row, "z", at).GetValue<float>(),
                    });
                }
            }
            sets.Add(set);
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

    static JsonNode Required(JsonObject row, string key, string where) =>
        row[key] ?? throw new FormatException($"{where} needs \"{key}\"");

    static Vector3 ReadVector3(JsonNode node)
    {
        if (node is not JsonArray a || a.Count != 3) { throw new FormatException($"{node.ToJsonString()} must be [x, y, z]"); }
        return new Vector3(a[0]!.GetValue<float>(), a[1]!.GetValue<float>(), a[2]!.GetValue<float>());
    }
}
