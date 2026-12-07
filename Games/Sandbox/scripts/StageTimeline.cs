using System.Numerics;
using System.Text.Json;
using System.Text.Json.Nodes;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// ステージの表（resources/stages/名前.stage.json）を読み、壁を出す。出し方は2つ（1つの表に両方書いてもよい）。
/// <list type="bullet">
/// <item><c>walls</c>: ゲームの時間で決めた時刻に、決めた物を決めた場所（ワールドの位置）へ出す。</item>
/// <item><c>sets</c>: 壁と雑魚のセット（resources/stages/wall_sets.json に名前で書いたプリセット）を、書いた順に1つずつ出す。
/// 置く場所はプレイヤーの x からの差（dx）と z。出すのは「前のセットの壁が全部消えた」かつ「ボスとの距離がそのセットの範囲に入った」とき。
/// 雑魚は壁と一緒に出るが、次を出す条件には数えない（倒し残しは歩き続ける）。</item>
/// </list>
/// 表が最後まで進み、敵（Enemy。ボスは数えない）が全部いなくなったらクリア。シーンに1つ置く。
/// </summary>
/// <remarks>
/// ランダムは使わない（毎回同じ。覚えて上手くなれる）。時間はゲームの時間（スロー・ヒットストップで遅れる）。
/// 表とプリセットは始まったときに1回だけ読む。書き換えたら再生し直す。
/// ボスとの距離は「プレイヤーの x − ボスの x」（ボスが左に居ると正）。ボスが居ない・倒れたときは距離を見ない。
/// </remarks>
public sealed class StageTimeline : Behaviour
{
    /// <summary>表の名前（resources/stages/ の stage.json の前）</summary>
    public string stage = "";
    /// <summary>クリアで出す UI（名前）。空なら出さない</summary>
    public string clearLabel = "UIClear";
    /// <summary>セットを置く基準（名前）。この x に dx を足した所へ置き、ボスとの距離もここから測る</summary>
    public string player = "player";
    /// <summary>ボス（名前）。セットを出す距離を測る相手</summary>
    public string boss = "Boss";

    /// <summary>始まってからの秒（入れ替えでも続きから。保存する）</summary>
    [SerializeField] float elapsed;
    /// <summary>クリアしたか（保存する）</summary>
    [SerializeField] bool cleared;
    /// <summary>次に出すセット（sets の何番目。保存する）</summary>
    [SerializeField] int nextSet;
    /// <summary>今出ているセットの壁の名前（, で区切る。入れ替えでも数え直せるように名前で持つ。保存する）</summary>
    [SerializeField] string setWalls = "";
    /// <summary>前のセットの壁が全部消えた時刻（秒。保存する）</summary>
    [SerializeField] float setGoneAt;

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

    /// <summary>プリセットの壁1枚。x はプレイヤーからの差、z はワールドの値</summary>
    sealed class SetWall
    {
        public required string Prefab;
        public float Dx;
        public float Z;
        public float YawDegrees;
    }

    /// <summary>プリセットの雑魚1体。x はプレイヤーからの差、z はワールドの値。高さはプレハブのまま</summary>
    sealed class SetEnemy
    {
        public required string Prefab;
        public float Dx;
        public float Z;
    }

    sealed class WallSet
    {
        public required string Name;
        /// <summary>出してよいボスとの距離（m）。この範囲に入るまで待つ</summary>
        public float MinBossDistance;
        public float MaxBossDistance;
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
    /// <summary>前のセットが消えてから次を出すまで、少なくとも待つ秒</summary>
    float setGapSeconds = 1.0f;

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
        if (nextSet >= sets.Count || elapsed < setsStartSeconds) { return; }

        // 前のセットの壁が1枚でも残っていれば待つ
        if (setWalls.Length > 0)
        {
            if (setWalls.Split(',').Any(name => World.Find(name) is not null)) { return; }
            setWalls = "";
            setGoneAt = elapsed;
        }
        if (nextSet > 0 && elapsed - setGoneAt < setGapSeconds) { return; }

        if (World.Find(player) is not Entity who) { return; }
        WallSet set = sets[nextSet];
        float x = who.Transform.Position.X;
        float? distance = BossDistance(x);
        if (distance is float d && (d < set.MinBossDistance || d > set.MaxBossDistance)) { return; }

        var names = new List<string>();
        foreach (SetWall w in set.Walls)
        {
            if (Place(w.Prefab, new Vector3(x + w.Dx, 0.0f, w.Z), w.YawDegrees) is not Entity entity) { continue; }
            if (set.LifeSeconds is float life) { entity.SetComponentJson("FallingWall", new JsonObject { ["lifeSeconds"] = life }.ToJsonString()); }
            names.Add(entity.Name);
        }
        setWalls = string.Join(',', names);
        foreach (SetEnemy e in set.Enemies) { PlaceEnemy(e, x); }
        string at = distance is float shown ? $"boss {shown:F1} m behind" : "no boss";
        Debug.Log($"[Sandbox] StageTimeline: set {nextSet} \"{set.Name}\" at x {x:F1} ({at}) at {elapsed:F2} s");
        ++nextSet;
    }

    void PlaceEnemy(SetEnemy e, float playerX)
    {
        if (World.Instantiate(e.Prefab) is not Entity entity)
        {
            Debug.LogError($"[Sandbox] StageTimeline: prefab \"{e.Prefab}\" was not found ({stage} at {elapsed:F2} s)");
            return;
        }
        Transform t = entity.Transform;
        t.Position = new Vector3(playerX + e.Dx, t.Position.Y, e.Z);
        entity.Transform = t;
    }

    /// <summary>プレイヤーの x − ボスの x。ボスが居ない・倒れたときは null（距離を見ない）</summary>
    float? BossDistance(float playerX)
    {
        if (boss.Length == 0 || World.Find(boss) is not Entity b) { return null; }
        if (b.GetComponent<Enemy>() is Enemy enemy && enemy.IsDead) { return null; }
        return playerX - b.Transform.Position.X;
    }

    // ---- 表を読む（JsonNode で読む。自分のクラスへ JsonSerializer で読まない: 入れ替えで古いコードを捨てられなくなる） ----

    const string kSetsPath = "resources/stages/wall_sets.json";
    static readonly string[] kTopKeys = [ "walls", "sets", "setsStartSeconds", "setGapSeconds" ];
    static readonly string[] kWallKeys = [ "atSeconds", "prefab", "position", "yawDegrees", "lifeSeconds", "size" ];
    static readonly string[] kPresetKeys = [ "description", "bossDistance", "lifeSeconds", "walls", "enemies" ];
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
            setGapSeconds = root["setGapSeconds"]?.GetValue<float>() ?? 1.0f;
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
            if (Required(preset, "bossDistance", where) is not JsonArray range || range.Count != 2)
            {
                throw new FormatException($"{where}: \"bossDistance\" must be [min, max]");
            }
            var set = new WallSet
            {
                Name = name,
                MinBossDistance = range[0]!.GetValue<float>(),
                MaxBossDistance = range[1]!.GetValue<float>(),
                LifeSeconds = preset["lifeSeconds"]?.GetValue<float>(),
            };
            if (set.MinBossDistance > set.MaxBossDistance) { Debug.LogError($"[Sandbox] StageTimeline: {where}: bossDistance min is more than max"); }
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
