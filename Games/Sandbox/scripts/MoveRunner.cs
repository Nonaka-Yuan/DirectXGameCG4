using System.Numerics;
using System.Text.Json;
using System.Text.Json.Nodes;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 攻撃のデータ（resources/moves/名前.moves.json）を流す仕組み。攻撃ごとの違いは全部 JSON で、ここには書かない。
/// </summary>
/// <remarks>
/// 進めるのはゲームの時間のフレーム（Time.FrameDelta）で、スロー・ヒットストップに従う。
/// 判定はフレームの数値だけで決まる（クリップの長さや骨の場所を見ない）。ファイルは書き換えると次の攻撃から効く。
/// </remarks>
public sealed class MoveRunner : Behaviour
{
    /// <summary>攻撃のデータの名前（resources/moves/名前.moves.json）</summary>
    public string moveSet = "robot";
    /// <summary>攻撃の間だけ有効にする、当たりのエンティティの名前（Collider を持つ子）</summary>
    public string hitboxEntity = "Hitbox";
    public string moveAction = "Move";
    public string idleClip = "Idle";
    public string runClip = "Run";

    /// <summary>今の攻撃の名前と、その中のフレーム（空なら攻撃していない。保存はされるが、見るためのもの）</summary>
    public string currentMove = "";
    public float moveFrame;

    MoveSetData data = new();
    string loadedPath = "";
    DateTime loadedTime;
    Entity? hitbox;
    float moveSpeed;
    string locomotion = "";
    /// <summary>押してから今までのフレーム。bufferFrames 以内なら、窓が開いたときに受け付ける</summary>
    readonly Dictionary<string, float> sincePressed = new();
    /// <summary>今の攻撃の当たりで、もう当てた相手（同じ相手に1回だけ）</summary>
    readonly HashSet<ulong> alreadyHit = new();
    bool hitboxOn;

    public override void Start()
    {
        LoadIfChanged();
        moveSpeed = ReadFloat(Entity, "CommandMove", "speed");
        foreach (Entity e in World.Query("Collider"))
        {
            if (e.Name == hitboxEntity) { hitbox = e; }
        }
        if (hitbox is null) { Debug.LogError($"[Sandbox] MoveRunner: no entity named \"{hitboxEntity}\" with a Collider"); }
        SetHitbox(null);
        currentMove = "";
    }

    public override void Update()
    {
        // 押した入力を覚える（少し早く押しても次の攻撃に入るように）
        foreach (string action in data.AllInputs())
        {
            if (Input(action).Pressed) { sincePressed[action] = 0.0f; }
            else if (sincePressed.TryGetValue(action, out float since)) { sincePressed[action] = since + Time.FrameDelta; }
        }

        if (currentMove.Length == 0)
        {
            UpdateIdle();
            return;
        }

        if (!data.moves.TryGetValue(currentMove, out MoveData? move))
        {
            EndMove();
            return;
        }

        moveFrame += Time.FrameDelta;
        UpdateStep(move);
        UpdateHitbox(move);
        if (TryCancel(move)) { return; }
        if (moveFrame >= move.totalFrames) { EndMove(); }
    }

    void UpdateIdle()
    {
        foreach ((string action, string first) in data.startMoves)
        {
            if (WasPressed(action))
            {
                StartMove(first);
                return;
            }
        }
        // 動いているかどうかで、待機と走りを切り替える
        string clip = Input(moveAction).Axis.LengthSquared() > 0.01f ? runClip : idleClip;
        if (clip != locomotion)
        {
            locomotion = clip;
            Entity.PlayAnimation(clip);
        }
    }

    bool WasPressed(string action) =>
        sincePressed.TryGetValue(action, out float since) && since <= data.bufferFrames;

    void StartMove(string name)
    {
        LoadIfChanged();
        if (!data.moves.TryGetValue(name, out MoveData? move))
        {
            Debug.LogError($"[Sandbox] MoveRunner: no move named \"{name}\" in {loadedPath}");
            return;
        }
        currentMove = name;
        moveFrame = 0.0f;
        locomotion = "";
        sincePressed.Clear();
        alreadyHit.Clear();
        SetHitbox(null);
        Entity.SetComponentJson("CommandMove", "{\"speed\":0}");
        Entity.PlayAnimation(move.clip, move.fadeFrames * Time.FrameSeconds, loop: false, restart: true);
        if (move.sound.Length > 0) { Audio.Play(move.sound, Transform.Position); }
    }

    void EndMove()
    {
        currentMove = "";
        moveFrame = 0.0f;
        SetHitbox(null);
        Entity.SetComponentJson("CommandMove", JsonSerializer.Serialize(new Dictionary<string, float> { ["speed"] = moveSpeed }));
    }

    /// <summary>攻撃の間に前へ踏み込む</summary>
    void UpdateStep(MoveData move)
    {
        if (move.step is not StepData step || moveFrame < step.startFrame || moveFrame >= step.endFrame) { return; }
        Transform t = Transform;
        t.Position += t.Forward * (step.speed * Time.DeltaTime);
        Transform = t;
    }

    void UpdateHitbox(MoveData move)
    {
        HitboxData? box = move.hitbox;
        bool active = box is not null && moveFrame >= box.startFrame && moveFrame < box.endFrame;
        if (active != hitboxOn) { SetHitbox(active ? box : null); }
        if (!active || hitbox is not Entity boxEntity) { return; }

        foreach (Hit hit in boxEntity.Hits)
        {
            if (!alreadyHit.Add(hit.Other.Id) || !hit.Other.Has("Health")) { continue; }
            ApplyHit(move, box!, hit);
        }
    }

    void ApplyHit(MoveData move, HitboxData box, Hit hit)
    {
        // 部品どうしは JSON の値でやり取りする（Health が読む）
        float hp = ReadFloat(hit.Other, "Health", "hp");
        Vector3 knock = Transform.Forward * box.knockbackSpeed;
        hit.Other.SetComponentJson("Health", JsonSerializer.Serialize(new Dictionary<string, float>
        {
            ["hp"] = hp - box.damage,
            ["stunFrames"] = box.stunFrames,
            ["knockX"] = knock.X,
            ["knockZ"] = knock.Z,
        }));
        if (box.hitStopFrames > 0.0f) { Time.HitStop(box.hitStopFrames); }
        if (box.effect.Length > 0) { Effect.Play(box.effect, hit.Point); }
        if (box.hitSound.Length > 0) { Audio.Play(box.hitSound, hit.Point); }
    }

    /// <summary>キャンセルの窓が開いている間に押してあれば、次の攻撃へ</summary>
    bool TryCancel(MoveData move)
    {
        foreach (CancelData cancel in move.cancels)
        {
            if (moveFrame >= cancel.startFrame && moveFrame < cancel.endFrame && WasPressed(cancel.input))
            {
                StartMove(cancel.to);
                return true;
            }
        }
        return false;
    }

    void SetHitbox(HitboxData? box)
    {
        hitboxOn = box is not null;
        if (hitbox is not Entity boxEntity) { return; }
        string json = box is null
            ? "{\"enabled\":false}"
            : JsonSerializer.Serialize(new Dictionary<string, object> { ["enabled"] = true, ["size"] = box.size, ["center"] = box.center });
        boxEntity.SetComponentJson("Collider", json);
    }

    /// <summary>ファイルが新しくなっていたら読む。知らないキーは問題として報告する（打ち間違いが黙って既定値にならないように）</summary>
    void LoadIfChanged()
    {
        string path = $"resources/moves/{moveSet}.moves.json";
        if (!File.Exists(path))
        {
            if (loadedPath != path) { Debug.LogError($"[Sandbox] MoveRunner: {path} was not found"); }
            loadedPath = path;
            return;
        }
        DateTime time = File.GetLastWriteTimeUtc(path);
        if (path == loadedPath && time == loadedTime) { return; }
        loadedPath = path;
        loadedTime = time;
        try
        {
            data = MoveSetData.Parse(File.ReadAllText(path), path);
            foreach ((string name, MoveData move) in data.moves)
            {
                foreach (CancelData cancel in move.cancels)
                {
                    if (!data.moves.ContainsKey(cancel.to)) { Debug.LogError($"[Sandbox] {path}: {name} cancels into unknown move \"{cancel.to}\""); }
                }
            }
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or FormatException)
        {
            Debug.LogError($"[Sandbox] {path}: {ex.Message}");
        }
    }

    static float ReadFloat(Entity entity, string component, string key)
    {
        string? json = entity.GetComponentJson(component);
        if (json is null) { return 0.0f; }
        return JsonNode.Parse(json)?[key]?.GetValue<float>() ?? 0.0f;
    }
}

// ---- 攻撃のデータの形（JSON と同じ名前。フレームは 60 で 1 秒） ----
// JsonSerializer で自分のクラスへ読まない。型の情報が捨てられずに残り、C# の入れ替えで古いコードを捨てられなくなる。
// JsonNode で読むと残らない。知らないキーは問題として報告する（打ち間違いが黙って既定値にならないように）

public sealed class MoveSetData
{
    /// <summary>押してからこのフレームまでは、次の攻撃の入力として覚えておく</summary>
    public float bufferFrames = 8.0f;
    /// <summary>何もしていないときに、どの入力でどの攻撃を始めるか</summary>
    public Dictionary<string, string> startMoves = new();
    public Dictionary<string, MoveData> moves = new();

    public IEnumerable<string> AllInputs()
    {
        var inputs = new HashSet<string>(startMoves.Keys);
        foreach (MoveData move in moves.Values)
        {
            foreach (CancelData cancel in move.cancels) { inputs.Add(cancel.input); }
        }
        return inputs;
    }

    public static MoveSetData Parse(string text, string path)
    {
        var options = new JsonDocumentOptions { CommentHandling = JsonCommentHandling.Skip, AllowTrailingCommas = true };
        JsonObject root = JsonNode.Parse(text, null, options)?.AsObject() ?? new JsonObject();
        var reader = new MoveReader(path);
        reader.CheckKeys(root, "top", "bufferFrames", "startMoves", "moves");
        var set = new MoveSetData { bufferFrames = MoveReader.Number(root, "bufferFrames", 8.0f) };
        if (root["startMoves"] is JsonObject starts)
        {
            foreach ((string action, JsonNode? move) in starts) { set.startMoves[action] = move?.GetValue<string>() ?? ""; }
        }
        if (root["moves"] is JsonObject moves)
        {
            foreach ((string name, JsonNode? move) in moves)
            {
                if (move is JsonObject o) { set.moves[name] = reader.Move(name, o); }
            }
        }
        return set;
    }
}

public sealed class MoveData
{
    public string clip = "";
    /// <summary>前の姿勢から混ぜるフレーム</summary>
    public float fadeFrames = 3.0f;
    /// <summary>攻撃全体の長さ。これを過ぎると動けるようになる（クリップの長さは関係ない）</summary>
    public float totalFrames = 30.0f;
    public string sound = "";
    public StepData? step;
    public HitboxData? hitbox;
    public List<CancelData> cancels = new();
}

public sealed class StepData
{
    public float startFrame;
    public float endFrame;
    /// <summary>前へ進む速さ（m/秒）</summary>
    public float speed;
}

public sealed class HitboxData
{
    public float startFrame;
    public float endFrame;
    /// <summary>親（キャラ）から見た当たりの箱</summary>
    public float[] center = [0.0f, 1.0f, 1.0f];
    public float[] size = [1.0f, 1.0f, 1.0f];
    public float damage;
    public float hitStopFrames;
    public float stunFrames;
    /// <summary>当てた相手を押す速さ（m/秒）</summary>
    public float knockbackSpeed;
    public string effect = "";
    public string hitSound = "";
}

public sealed class CancelData
{
    public float startFrame;
    public float endFrame;
    public string input = "";
    public string to = "";
}

/// <summary>JSON から読む役</summary>
sealed class MoveReader(string path)
{
    public void CheckKeys(JsonObject o, string where, params string[] known)
    {
        foreach ((string key, JsonNode? _) in o)
        {
            if (!key.StartsWith('_') && Array.IndexOf(known, key) < 0)
            {
                Debug.LogError($"[Sandbox] {path}: {where}: unknown key \"{key}\"");
            }
        }
    }

    public static float Number(JsonObject o, string key, float fallback) => o[key]?.GetValue<float>() ?? fallback;
    static string Text(JsonObject o, string key) => o[key]?.GetValue<string>() ?? "";
    static float[] Vector(JsonObject o, string key, float[] fallback) =>
        o[key] is JsonArray a && a.Count == 3 ? [a[0]!.GetValue<float>(), a[1]!.GetValue<float>(), a[2]!.GetValue<float>()] : fallback;

    public MoveData Move(string name, JsonObject o)
    {
        CheckKeys(o, name, "clip", "fadeFrames", "totalFrames", "sound", "step", "hitbox", "cancels");
        var move = new MoveData
        {
            clip = Text(o, "clip"),
            fadeFrames = Number(o, "fadeFrames", 3.0f),
            totalFrames = Number(o, "totalFrames", 30.0f),
            sound = Text(o, "sound"),
        };
        if (o["step"] is JsonObject step)
        {
            CheckKeys(step, name + ".step", "startFrame", "endFrame", "speed");
            move.step = new StepData { startFrame = Number(step, "startFrame", 0.0f), endFrame = Number(step, "endFrame", 0.0f), speed = Number(step, "speed", 0.0f) };
        }
        if (o["hitbox"] is JsonObject box)
        {
            CheckKeys(box, name + ".hitbox", "startFrame", "endFrame", "center", "size", "damage", "hitStopFrames", "stunFrames", "knockbackSpeed", "effect", "hitSound");
            var hitbox = new HitboxData
            {
                startFrame = Number(box, "startFrame", 0.0f),
                endFrame = Number(box, "endFrame", 0.0f),
                damage = Number(box, "damage", 0.0f),
                hitStopFrames = Number(box, "hitStopFrames", 0.0f),
                stunFrames = Number(box, "stunFrames", 0.0f),
                knockbackSpeed = Number(box, "knockbackSpeed", 0.0f),
                effect = Text(box, "effect"),
                hitSound = Text(box, "hitSound"),
            };
            hitbox.center = Vector(box, "center", hitbox.center);
            hitbox.size = Vector(box, "size", hitbox.size);
            move.hitbox = hitbox;
        }
        if (o["cancels"] is JsonArray cancels)
        {
            foreach (JsonNode? c in cancels)
            {
                if (c is not JsonObject cancel) { continue; }
                CheckKeys(cancel, name + ".cancels", "startFrame", "endFrame", "input", "to");
                move.cancels.Add(new CancelData { startFrame = Number(cancel, "startFrame", 0.0f), endFrame = Number(cancel, "endFrame", 0.0f), input = Text(cancel, "input"), to = Text(cancel, "to") });
            }
        }
        return move;
    }
}
