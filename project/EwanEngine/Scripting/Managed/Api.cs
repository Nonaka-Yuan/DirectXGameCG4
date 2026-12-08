using System.Numerics;
using System.Text;
using System.Text.Json.Nodes;
using EwanEngine.Interop;

namespace EwanEngine;

// ゲームのスクリプトが触る API。C++ の World / Entity / コンポーネントを、境目の関数越しに見せます。

/// <summary>
/// C# で書くシステム。シーンの JSON の "systems" に**クラス名**（または [SystemName] の名前）で並べると回ります。
/// </summary>
/// <remarks>
/// C++ の ISystem と同じく、Update は固定の刻みで回ります。動く物は「毎秒の値 × Time.DeltaTime」で進めてください。
/// システムのフィールドに置いた値は、スクリプトの入れ替えやシーンの読み直しで消えます。
/// 残したい値はコンポーネントに置いてください。
/// </remarks>
public abstract class ScriptSystem
{
    public virtual void Update(World world) { }

    /// <summary>描画1回ぶん。値を書き換えないでください</summary>
    public virtual void Draw(World world) { }
}

/// <summary>JSON に書く名前をクラス名から変えたいときに付けます</summary>
[AttributeUsage(AttributeTargets.Class)]
public sealed class SystemNameAttribute(string name) : Attribute
{
    public string Name { get; } = name;
}

/// <summary>
/// ゲームの時間（Unity の Time にあたる）。Update の間だけ有効です。
/// </summary>
/// <remarks>
/// - 更新は固定の刻みで回ります。動く物は「毎秒の値 × <see cref="DeltaTime"/>」で進めます。
/// - **時間は秒でもフレームでも書けます。** 1フレーム ＝ 1/60 秒のゲームの時間。格闘の発生・持続・硬直はフレームで書き、
///   <see cref="FrameDelta"/> を足して数えます（<c>frame += Time.FrameDelta; if (frame >= 7) { ... }</c>）。
/// - スロー（<see cref="TimeScale"/>）とヒットストップ（<see cref="HitStop"/>）は DeltaTime と FrameDelta に効きます。
///   入力の猶予のように人の手の速さで数える物は <see cref="UnscaledDeltaTime"/>。
/// - エディタで止めている間は Update が呼ばれません。
/// </remarks>
public static class Time
{
    /// <summary>今回っている World（Host が Update / Draw の頭で入れる）</summary>
    internal static nint CurrentWorld;

    /// <summary>1フレーム（60fps 基準）の秒</summary>
    public const float FrameSeconds = 1.0f / 60.0f;

    static unsafe TimeData Read()
    {
        TimeData data = default;
        if (CurrentWorld != 0) { Host.Api->GetTime(CurrentWorld, &data); }
        return data;
    }

    /// <summary>この更新で進むゲームの時間（秒）。スロー・ヒットストップが効く</summary>
    public static float DeltaTime => Read().DeltaTime;
    /// <summary>この更新で進んだフレーム数（等速で 1、スロー 0.5 で 0.5、ヒットストップ中は 0）</summary>
    public static float FrameDelta => Read().FrameDelta;
    /// <summary>スロー・ヒットストップに左右されない、この更新の秒</summary>
    public static float UnscaledDeltaTime => Read().UnscaledDeltaTime;
    /// <summary>ゲームを始めてからのゲームの時間（秒）</summary>
    public static float TimeSinceStart => Read().Time;
    public static float UnscaledTimeSinceStart => Read().UnscaledTime;
    public static bool IsHitStopped => Read().HitStopped != 0;

    /// <summary>時間の速さ（1 = 等速、0.5 = 半分、0 = 止める）</summary>
    public static unsafe float TimeScale
    {
        get => Read().TimeScale;
        set { if (CurrentWorld != 0) { Host.Api->SetTimeScale(CurrentWorld, value); } }
    }

    /// <summary>実際のフレームで <paramref name="frames"/> の間、ゲームの時間を止める（スロー中でも長さは同じ）</summary>
    public static unsafe void HitStop(float frames)
    {
        if (CurrentWorld != 0) { Host.Api->HitStop(CurrentWorld, frames); }
    }

    /// <summary>フレーム数を秒に（1フレーム ＝ 1/60 秒）</summary>
    public static float Frames(float frames) => frames * FrameSeconds;
}

/// <summary>
/// シーンの切り替え（Unity の SceneManager にあたる）。シーンは <c>resources/scenes/</c> の JSON のファイル名で呼びます。
/// </summary>
/// <remarks>
/// - 切り替えは予約です。今の更新の終わりに暗転を始め、覆い切ってから次のシーンを読みます（この更新は最後まで回ります）。
/// - 次のシーンでは、このシーンの物（エンティティ・Behaviour のフィールド）は全部消えます。残したい値は <see cref="GameState"/> へ。
/// - フォルダに分けても名前は変わりません（<c>stages/stage1.json</c> も <c>"stage1"</c>）。
/// - 行き先を C# に書かずに、ゲームの流れの出口の名前で移るなら <see cref="Exit"/>（Game Flow Editor で線を引く）。
/// </remarks>
public static class Scene
{
    /// <summary>今のシーンの名前</summary>
    public static unsafe string Name
    {
        get
        {
            int length = Host.Api->GetSceneName(null, 0);
            var buffer = new byte[length + 1];
            fixed (byte* b = buffer) { Host.Api->GetSceneName(b, buffer.Length); }
            return Encoding.UTF8.GetString(buffer, 0, length);
        }
    }

    /// <summary>
    /// 名前のシーンへ切り替えます（暗転あり）。見つからない・ほかの切り替えの途中なら false（問題として報告されます）
    /// </summary>
    public static bool Load(string name) => Load(name, fade: true);

    /// <param name="fade">false なら暗転せず、この更新の終わりにすぐ切り替える</param>
    public static unsafe bool Load(string name, bool fade)
    {
        fixed (byte* n = Utf8.Z(name)) { return Host.Api->LoadScene(n, fade ? 1 : 0) != 0; }
    }

    /// <summary>今のシーンをファイルから読み直します（やり直し）。GameState はそのまま</summary>
    public static bool Reload() => Load(Name);

    /// <summary>
    /// ゲームの流れ（Game Flow Editor・resources/game_flow.json）の出口を通って、次のシーンへ移ります（予約）。
    /// 行き先と暗転は線が決めます（シーンは次のシーンの名前を知らなくてよい）。
    /// 今のシーンにその出口が無ければ「どこからでも」の出口を探し、どちらにも無ければ false（問題として報告されます）。
    /// </summary>
    public static unsafe bool Exit(string exit)
    {
        fixed (byte* e = Utf8.Z(exit)) { return Host.Api->ExitScene(e) != 0; }
    }
}

/// <summary>
/// シーンをまたいで残る値（スコア・進み具合・選んだキャラ）。キー → 数・文字・真偽。
/// </summary>
/// <remarks>
/// - シーンを切り替えても、スクリプトを入れ替えても消えません（static のフィールドは入れ替えで消えます）。
///   消えるのはゲームの作り直しと <see cref="Clear"/> だけ。
/// - エディタでは、停止すると再生を始めたときの値へ戻ります。
/// - 型を変えて入れ直してもかまいません。読むときに型が違えば既定値が返ります。
/// </remarks>
public static class GameState
{
    public static bool Has(string key) => Read(key) != null;

    public static int GetInt(string key, int defaultValue = 0) =>
        Read(key) is JsonValue v && v.TryGetValue(out double d) ? (int)Math.Round(d) : defaultValue;
    public static float GetFloat(string key, float defaultValue = 0.0f) =>
        Read(key) is JsonValue v && v.TryGetValue(out double d) ? (float)d : defaultValue;
    public static string GetString(string key, string defaultValue = "") =>
        Read(key) is JsonValue v && v.TryGetValue(out string? s) && s != null ? s : defaultValue;
    public static bool GetBool(string key, bool defaultValue = false) =>
        Read(key) is JsonValue v && v.TryGetValue(out bool b) ? b : defaultValue;

    public static void SetInt(string key, int value) => Write(key, JsonValue.Create(value).ToJsonString());
    public static void SetFloat(string key, float value) => Write(key, JsonValue.Create(value).ToJsonString());
    public static void SetString(string key, string value) => Write(key, JsonValue.Create(value).ToJsonString());
    public static void SetBool(string key, bool value) => Write(key, value ? "true" : "false");

    public static void Remove(string key) => Write(key, "null");

    public static unsafe void Clear() => Host.Api->ClearGameState();

    static unsafe JsonNode? Read(string key)
    {
        byte[] k = Utf8.Z(key);
        fixed (byte* kp = k)
        {
            int length = Host.Api->GetGameState(kp, null, 0);
            if (length < 0) { return null; }
            var buffer = new byte[length + 1];
            fixed (byte* b = buffer) { Host.Api->GetGameState(kp, b, buffer.Length); }
            return JsonNode.Parse(Encoding.UTF8.GetString(buffer, 0, length));
        }
    }

    static unsafe void Write(string key, string json)
    {
        fixed (byte* k = Utf8.Z(key))
        fixed (byte* j = Utf8.Z(json))
        {
            Host.Api->SetGameState(k, j);
        }
    }
}

/// <summary>
/// エフェクト（resources/effects/名前.effect.json）を出す。
/// </summary>
/// <remarks>
/// - 出すとエフェクトだけを持つエンティティができ、終わると勝手に消えます（当たった時の火花・爆発）。
/// - ずっと出し続ける物（たき火・ブースター）は、シーンかプレハブのエンティティに EffectEmitter 部品を付けます。
/// - **見た目だけです。** 粒の場所はゲームのロジックから読めません。当たる物はエンティティと Collider で作ります。
/// </remarks>
public static class Audio
{
    /// <summary>名前の音を鳴らします（resources/sounds/ のファイルの名前）。場所が無いので、どこでも同じ音量です（UI など）。見つからなければ 0（問題として報告されます）</summary>
    public static uint Play(string name, float volume = 1.0f, float pitch = 1.0f) => PlayCore(name, null, volume, pitch);

    /// <summary>場所を決めて鳴らします。カメラからの距離で小さくなり、左右に振れます</summary>
    public static uint Play(string name, Vector3 position, float volume = 1.0f, float pitch = 1.0f) => PlayCore(name, position, volume, pitch);

    static unsafe uint PlayCore(string name, Vector3? position, float volume, float pitch)
    {
        fixed (byte* n = Utf8.Z(name))
        {
            if (position is Vector3 p)
            {
                float* at = stackalloc float[3] { p.X, p.Y, p.Z };
                return Host.Api->PlayAudio(n, at, volume, pitch);
            }
            return Host.Api->PlayAudio(n, null, volume, pitch);
        }
    }

    /// <summary>Play が返した番号の音を止めます。もう鳴り終わっていても何も起きません</summary>
    public static unsafe void Stop(uint handle) => Host.Api->StopAudio(handle);

    /// <summary>グループ（"bgm"・"se"・"ui" など。"master" は全体）の音量を変えます。設定画面の音量スライダーに</summary>
    public static unsafe void SetGroupVolume(string group, float volume)
    {
        fixed (byte* n = Utf8.Z(group)) { Host.Api->SetAudioGroupVolume(n, volume); }
    }

    public static unsafe float GetGroupVolume(string group)
    {
        fixed (byte* n = Utf8.Z(group)) { return Host.Api->GetAudioGroupVolume(n); }
    }
}

/// <summary>BGM（1曲だけ。シーンが替わっても鳴り続ける）</summary>
public static class Music
{
    /// <summary>曲を切り替えます。前の曲から fadeSeconds 秒でつなぎます。同じ曲が鳴っていれば何もしません。見つからなければ false</summary>
    public static unsafe bool Play(string name, float fadeSeconds = 1.0f)
    {
        fixed (byte* n = Utf8.Z(name)) { return Host.Api->PlayMusic(n, fadeSeconds) != 0; }
    }

    /// <summary>曲を止めます（fadeSeconds 秒で小さくしてから）</summary>
    public static unsafe void Stop(float fadeSeconds = 1.0f) => Host.Api->StopMusic(fadeSeconds);
}

/// <summary>
/// ゲームのカメラ（使っているカメラ。優先度・ブレンド・揺れを重ねた見せる姿勢）。docs/design/camera.md
/// </summary>
/// <remarks>追う・回す・切り替えるは部品（CameraFollow・Camera の priority・CameraZone）で書く。ここは揺らすのと、向きを読むだけ</remarks>
public static class Camera
{
    /// <summary>
    /// 使っているカメラを揺らします。strength は 0〜1 の目安（足し合わせて 1 で止まる）。本当の時間で seconds 秒かけて消えます（ヒットストップの間も揺れる）
    /// </summary>
    public static unsafe void Shake(float strength, float seconds = 0.3f) => Host.Api->CameraShake(strength, seconds);

    /// <summary>使っているカメラの場所（前の更新の見せる姿勢）。カメラが無ければ (0,0,0)</summary>
    public static Vector3 Position => Read(out Vector3 position, out _, out _) ? position : Vector3.Zero;

    /// <summary>使っているカメラの前の向き（長さ1。照準などに）。カメラが無ければ +Z</summary>
    public static Vector3 Forward => Read(out _, out Vector3 forward, out _) ? forward : Vector3.UnitZ;

    /// <summary>使っているカメラの視野角（度。ブレンドの途中は混ぜた値）</summary>
    public static float FovDegrees => Read(out _, out _, out float fov) ? fov : 45.0f;

    static unsafe bool Read(out Vector3 position, out Vector3 forward, out float fov)
    {
        float* v = stackalloc float[7];
        bool ok = Host.Api->GetCamera(Time.CurrentWorld, v) != 0;
        position = new Vector3(v[0], v[1], v[2]);
        forward = new Vector3(v[3], v[4], v[5]);
        fov = v[6];
        return ok;
    }
}

public static class Effect
{
    /// <summary>名前のエフェクトを位置に出します。見つからなければ null（問題として報告されます）</summary>
    public static Entity? Play(string name, Vector3 position) => Play(name, position, Quaternion.Identity);

    /// <summary>向きも決めて出します（エフェクトの「上」や向きは、この回転で回ります）</summary>
    public static unsafe Entity? Play(string name, Vector3 position, Quaternion rotation)
    {
        if (Time.CurrentWorld == 0) { return null; }
        var at = new TransformData
        {
            PX = position.X, PY = position.Y, PZ = position.Z,
            QX = rotation.X, QY = rotation.Y, QZ = rotation.Z, QW = rotation.W,
            SX = 1, SY = 1, SZ = 1,
        };
        fixed (byte* n = Utf8.Z(name))
        {
            ulong id = Host.Api->PlayEffect(Time.CurrentWorld, n, &at);
            return id == 0 ? null : new Entity(new World(Time.CurrentWorld), id);
        }
    }

    /// <summary>新しく出すのをやめます（出ている粒は寿命まで動いてから消えます）。EffectEmitter が無ければ false</summary>
    public static unsafe bool Stop(Entity entity) => Host.Api->StopEffect(entity.World.Ptr, entity.Id) != 0;
}

/// <summary>
/// 画面の効果を、演出で一瞬だけ上乗せします（必殺技のラジアルブラー・被弾の赤いフラッシュなど）。
/// </summary>
/// <remarks>
/// - 普段の見た目はシーンの <c>PostProcess</c> 部品。ここはその上に足すだけで、部品の値は書き換えません（再生を止めれば元のまま）。
/// - 足した強さは **ゲームの時間** で seconds 秒かけて 0 へ消えます（始めが強く、すぐ弱まる）。スローなら遅く消え、
///   ヒットストップの間は止まったまま残ります。フレームで書くなら <c>Time.Frames(20)</c>。
/// - 同じ効果を重ねると、足さずにいちばん強い物が出ます（連打しても白く飛びません）。
/// - 名前は部品のキーと同じ: "radialBlur"・"chromaticAberration"・"vignette"・"grain"・"flash"。強さの意味も部品の intensity と同じ。
/// - 見た目だけです。ゲームの挙動の根拠にしないでください（今の強さは読めません）。
/// </remarks>
public static class PostEffects
{
    /// <summary>名前の効果を strength 足し、seconds 秒で消します。知らない名前なら false（問題として報告されます）</summary>
    public static unsafe bool Kick(string effect, float strength, float seconds)
    {
        if (Time.CurrentWorld == 0) { return false; }
        fixed (byte* n = Utf8.Z(effect)) { return Host.Api->PostKick(Time.CurrentWorld, n, strength, seconds, null) != 0; }
    }

    /// <summary>画面を color（sRGB、0〜1）で覆い、seconds 秒で消します。strength 1 で全部その色</summary>
    public static unsafe void Flash(Vector3 color, float strength, float seconds)
    {
        if (Time.CurrentWorld == 0) { return; }
        float* c = stackalloc float[3] { color.X, color.Y, color.Z };
        fixed (byte* n = Utf8.Z("flash")) { Host.Api->PostKick(Time.CurrentWorld, n, strength, seconds, c); }
    }

    /// <summary>上乗せを全部すぐ消します</summary>
    public static unsafe void Clear()
    {
        if (Time.CurrentWorld != 0) { Host.Api->ClearPostKicks(Time.CurrentWorld); }
    }
}

public static class Debug
{
    public static unsafe void Log(string message)
    {
        fixed (byte* p = Utf8.Z(message)) { Host.Api->Log(p); }
    }

    /// <summary>直してほしい問題として報告する（ログに出し、起動テスト -smoke の合否に効く）</summary>
    public static unsafe void LogError(string message)
    {
        fixed (byte* p = Utf8.Z(message)) { Host.Api->ReportProblem(p); }
    }
}

/// <summary>今回った World。システムの Update / Draw の間だけ有効です（覚えておかないでください）</summary>
// unsafe は型ではなくメンバごとに付ける（yield を使う Query を unsafe の中に置かないため）
public readonly struct World
{
    internal readonly nint Ptr;
    internal World(nint ptr) { Ptr = ptr; }

    public unsafe int EntityCount => Host.Api->EntityCount(Ptr);

    public unsafe Entity this[int index] => new(this, Host.Api->EntityAt(Ptr, index));

    /// <summary>
    /// プレハブ（resources/prefabs/名前.json）を出して、親のエンティティを返します。プレハブが無ければ null。
    /// </summary>
    /// <remarks>
    /// すぐに作られます。出したフレームから Transform・Collision・Render が扱い、Behaviour は次の更新から動きます。
    /// 名前は重ならないよう付け直されます（Shot、Shot#2 …）。
    /// </remarks>
    public unsafe Entity? Instantiate(string prefab)
    {
        fixed (byte* p = Utf8.Z(prefab))
        {
            ulong id = Host.Api->Instantiate(Ptr, p, null);
            return id == 0 ? null : new Entity(this, id);
        }
    }

    /// <summary>位置と回転を決めて出します</summary>
    public unsafe Entity? Instantiate(string prefab, Vector3 position, Quaternion rotation)
    {
        var at = new TransformData
        {
            PX = position.X, PY = position.Y, PZ = position.Z,
            QX = rotation.X, QY = rotation.Y, QZ = rotation.Z, QW = rotation.W,
            SX = 1, SY = 1, SZ = 1,
        };
        fixed (byte* p = Utf8.Z(prefab))
        {
            ulong id = Host.Api->Instantiate(Ptr, p, &at);
            return id == 0 ? null : new Entity(this, id);
        }
    }

    public Entity? Instantiate(string prefab, Vector3 position) => Instantiate(prefab, position, Quaternion.Identity);

    /// <summary>名前で最初に見つかったエンティティ。無ければ null（プレハブから出した物は Shot#2 のように名前が付け直されます）</summary>
    public unsafe Entity? Find(string name)
    {
        fixed (byte* n = Utf8.Z(name))
        {
            ulong id = Host.Api->FindEntityByName(Ptr, n);
            return id == 0 ? null : new Entity(this, id);
        }
    }

    /// <summary>指定したコンポーネントを全部持つエンティティ（C++ の World::ForEach と同じ）</summary>
    public IEnumerable<Entity> Query(params string[] components)
    {
        // 名前の変換は1回だけ。エンティティごとにやると重い
        var names = new byte[components.Length][];
        for (int i = 0; i < components.Length; ++i) { names[i] = Utf8.Z(components[i]); }

        int count = EntityCount;
        for (int i = 0; i < count; ++i)
        {
            Entity entity = this[i];
            bool hasAll = true;
            foreach (byte[] name in names)
            {
                if (!entity.Has(name)) { hasAll = false; break; }
            }
            if (hasAll) { yield return entity; }
        }
    }
}

/// <summary>エンティティ1つ。中身は番号だけで、読み書きはそのつど C++ へ問い合わせます</summary>
public readonly unsafe struct Entity
{
    public readonly World World;
    public readonly ulong Id;
    internal Entity(World world, ulong id) { World = world; Id = id; }

    public string Name
    {
        get
        {
            Span<byte> buffer = stackalloc byte[256];
            int length;
            fixed (byte* p = buffer) { length = Host.Api->GetName(World.Ptr, Id, p, buffer.Length); }
            return Encoding.UTF8.GetString(buffer[..Math.Clamp(length, 0, buffer.Length)]);
        }
    }

    public bool Has(string component) => Has(Utf8.Z(component));

    /// <summary>まだ World にいるか（消したものは、その更新の終わりまでは true のまま）</summary>
    public bool IsAlive
    {
        get
        {
            Span<byte> buffer = stackalloc byte[1];
            fixed (byte* p = buffer) { return Host.Api->GetName(World.Ptr, Id, p, 0) >= 0; }
        }
    }

    /// <summary>
    /// 消します（予約。実際に消えるのはこの更新の終わり）。子・孫と、同じプレハブから出た部品もまとめて消えます。
    /// </summary>
    public void Destroy() => Host.Api->Destroy(World.Ptr, Id);

    internal bool Has(byte[] nameZ)
    {
        fixed (byte* p = nameZ) { return Host.Api->HasComponent(World.Ptr, Id, p) != 0; }
    }

    /// <summary>Transform の値（コピー）。書き換えたら代入し直してください: <c>var t = e.Transform; t.Position.Y += 1; e.Transform = t;</c></summary>
    public Transform Transform
    {
        get
        {
            TransformData d;
            Host.Api->GetTransform(World.Ptr, Id, &d);
            return new Transform
            {
                Position = new Vector3(d.PX, d.PY, d.PZ),
                Rotation = new Quaternion(d.QX, d.QY, d.QZ, d.QW),
                Scale = new Vector3(d.SX, d.SY, d.SZ),
            };
        }
        set
        {
            var d = new TransformData
            {
                PX = value.Position.X, PY = value.Position.Y, PZ = value.Position.Z,
                QX = value.Rotation.X, QY = value.Rotation.Y, QZ = value.Rotation.Z, QW = value.Rotation.W,
                SX = value.Scale.X, SY = value.Scale.Y, SZ = value.Scale.Z,
            };
            Host.Api->SetTransform(World.Ptr, Id, &d);
        }
    }

    /// <summary>
    /// このエンティティに付いた C# の部品（T か、T を継いだ・T を実装した物）。無ければ null。
    /// </summary>
    /// <remarks>
    /// 取った部品の public なメソッドをそのまま呼べます: <c>hit.Other.GetComponent&lt;Health&gt;()?.TakeHit(...)</c>。
    /// 相手の Start がまだのことがあります（出した直後の更新）。フィールドに持ち続けるなら、相手が消えていないかを Entity.IsAlive で確かめてください。
    /// </remarks>
    public T? GetComponent<T>() where T : class => Host.FindBehaviour<T>(this);

    /// <summary>親。無ければ null</summary>
    public Entity? Parent
    {
        get
        {
            ulong id = Host.Api->GetParent(World.Ptr, Id);
            return id == 0 ? null : new Entity(World, id);
        }
    }

    /// <summary>
    /// 子・孫を名前で探します（近い順）。無ければ null。
    /// </summary>
    /// <remarks>プレハブを何体出しても、そのプレハブの中で書いた名前で見つかります（"Hitbox#2" は "Hitbox" で）。全体を名前で探す World.Find と違い、別の個体の子を取り違えません</remarks>
    public Entity? FindChild(string name)
    {
        fixed (byte* n = Utf8.Z(name))
        {
            ulong id = Host.Api->FindChild(World.Ptr, Id, n);
            return id == 0 ? null : new Entity(World, id);
        }
    }

    /// <summary>
    /// 入力元としてボタンの操作を書きます（AI 用）。押している間、更新ごとに true で呼びます。呼ばなかった更新は「押していない」です。
    /// </summary>
    /// <returns>InputCommand かその操作が無ければ false（問題として1回だけ報告します）</returns>
    /// <remarks>人の入力元と同じ所に書くので、Pressed などの判定は同じです。効くのは次の更新の InputCommand からです。</remarks>
    public bool SetInput(string action, bool down)
    {
        fixed (byte* a = Utf8.Z(action)) { return Host.Api->SetActionSource(World.Ptr, Id, a, down ? 1 : 0, 0.0f, 0.0f) != 0; }
    }

    /// <summary>入力元として2軸の操作を書きます（AI 用。長さは1まで）。倒している間、更新ごとに呼びます</summary>
    public bool SetInput(string action, Vector2 axis)
    {
        fixed (byte* a = Utf8.Z(action)) { return Host.Api->SetActionSource(World.Ptr, Id, a, 0, axis.X, axis.Y) != 0; }
    }

    /// <summary>CharacterBody の窓口。部品が無ければ null</summary>
    public CharacterBody? Character => Host.Api->GetCharacter(World.Ptr, Id, null) != 0 ? new CharacterBody(this) : null;

    /// <summary>InputCommand の操作1つ。名前が無ければ全部「押していない」</summary>
    public InputAction Input(string action)
    {
        ActionData d;
        fixed (byte* p = Utf8.Z(action))
        {
            if (Host.Api->GetAction(World.Ptr, Id, p, &d) == 0) { return default; }
        }
        return new InputAction
        {
            Down = d.Down != 0,
            Pressed = d.Pressed != 0,
            Released = d.Released != 0,
            DoubleTap = d.DoubleTap != 0,
            SingleTap = d.SingleTap != 0,
            Axis = new Vector2(d.AxisX, d.AxisY),
            TapDirection = new Vector2(d.TapX, d.TapY),
        };
    }

    /// <summary>
    /// どの C++ コンポーネントでも、シーンの JSON と同じ形で読みます。無ければ null。
    /// </summary>
    /// <remarks>専用の窓口（Transform など）が無い部品を触るための逃げ道です。遅いので毎フレーム大量には使わないでください</remarks>
    public string? GetComponentJson(string component)
    {
        byte[] name = Utf8.Z(component);
        fixed (byte* n = name)
        {
            int length = Host.Api->GetComponentJson(World.Ptr, Id, n, null, 0);
            if (length < 0) { return null; }
            var buffer = new byte[length + 1];
            fixed (byte* b = buffer) { Host.Api->GetComponentJson(World.Ptr, Id, n, b, buffer.Length); }
            return Encoding.UTF8.GetString(buffer, 0, length);
        }
    }

    /// <summary>
    /// 今当たっている相手（Collider の、前の Collision の結果のうち Enter と Stay）。Collider が無ければ空。
    /// </summary>
    /// <remarks>当たり始め・離れたを知りたいときは Behaviour の OnHitEnter / OnHitExit を書いてください</remarks>
    public Hit[] Hits
    {
        get
        {
            var all = ReadHits();
            return Array.FindAll(all, h => h.Phase != HitPhase.Exit);
        }
    }

    /// <summary>このエンティティに届いたボタンの控え（OnUIAction へ渡す）</summary>
    internal (string Action, Entity Source)[] ReadUIActions()
    {
        int count = Host.Api->GetUIActions(World.Ptr, Id, null, 0);
        if (count <= 0) { return []; }
        var data = new UIActionData[count];
        (string, Entity)[] result;
        // 名前は固定長の byte の並び。配列を固定している間に読む
        fixed (UIActionData* p = data)
        {
            count = Math.Min(count, Host.Api->GetUIActions(World.Ptr, Id, p, data.Length));
            result = new (string, Entity)[count];
            for (int i = 0; i < count; ++i)
            {
                byte* name = p[i].Action;
                int length = 0;
                while (length < 64 && name[length] != 0) { ++length; }
                result[i] = (Encoding.UTF8.GetString(name, length), new Entity(World, p[i].Source));
            }
        }
        return result;
    }

    /// <summary>
    /// Image のゲージの塗り（0〜1）を書き換えます。Image が無ければ false。変わったときだけ呼んでください（中身は SetComponentJson）
    /// </summary>
    public bool SetFill(float amount) =>
        SetComponentJson("Image", "{\"fill\":{\"amount\":" + Math.Clamp(amount, 0.0f, 1.0f).ToString(System.Globalization.CultureInfo.InvariantCulture) + "}}");

    /// <summary>
    /// カメラの優先度を変えます（Camera の priority）。使うカメラは active のうち優先度のいちばん大きい物で、切り替わるときは新しいカメラの blendSeconds でなめらかに移ります。Camera が無ければ false
    /// </summary>
    public bool SetCameraPriority(int priority) =>
        SetComponentJson("Camera", "{\"priority\":" + priority.ToString(System.Globalization.CultureInfo.InvariantCulture) + "}");

    /// <summary>
    /// UI の状態を決めます（UIStates に書いた名前。"open" など）。UIStates が無ければ false。
    /// "" で、Button の状態（normal / hover / pressed / disabled）に戻ります。子の UIStates もこの状態になります（子が自分で決めていなければ）。
    /// </summary>
    /// <remarks>見た目だけです（保存してある値は変わりません）。状態が変わると、UIStates の seconds 秒でなめらかに移ります。中身は SetComponentJson</remarks>
    public bool SetUIState(string state) =>
        SetComponentJson("UIStates", System.Text.Json.JsonSerializer.Serialize(new Dictionary<string, string> { ["state"] = state ?? "" }));

    /// <summary>
    /// UI の動き（resources/ui/motions/ の名前.uimotion.json）を流します。restart なら流れていても頭から。無い動き・UI でなければ false。
    /// </summary>
    /// <remarks>見た目だけです（保存してある値は変わりません）。長さや終わったかは読めません（ゲームの流れは JSON の秒で決めます）</remarks>
    public unsafe bool PlayUIMotion(string name, bool restart = true)
    {
        fixed (byte* n = Utf8.Z(name)) { return Host.Api->UICommand(World.Ptr, Id, 0, n, restart ? 1 : 0) != 0; }
    }

    /// <summary>流している動きをやめます（保存してある値に戻ります）。流れていなければ false</summary>
    public unsafe bool StopUIMotion(string name)
    {
        fixed (byte* n = Utf8.Z(name)) { return Host.Api->UICommand(World.Ptr, Id, 1, n, 0) != 0; }
    }

    /// <summary>UI を出します（visible を true に）。UIMotion の show があれば、それが流れます</summary>
    public unsafe bool ShowUI() => Host.Api->UICommand(World.Ptr, Id, 2, null, 0) != 0;

    /// <summary>UI を消します。UIMotion の hide があれば、流し終えてから消します</summary>
    public unsafe bool HideUI() => Host.Api->UICommand(World.Ptr, Id, 3, null, 0) != 0;

    /// <summary>
    /// このボタンを、パッド・キーで選んでいる物にします（メニューを開いたときに最初の物を選ぶ）。押せない・ボタンでなければ false。
    /// 選んでいる物は UIStates の selected の見た目になり、選ぶ操作で隣のボタンへ、決める操作で押せます（割り当ては resources/input/ui.json の Navigate / Submit。無ければ十字キー・矢印 / A・Enter）
    /// </summary>
    public unsafe bool FocusUI() => Host.Api->UICommand(World.Ptr, Id, 4, null, 0) != 0;

    /// <summary>パッド・キーで選んでいる物を無くします（メニューを閉じたとき）。これが選ばれていなくても無くします</summary>
    public unsafe bool ClearUIFocus() => Host.Api->UICommand(World.Ptr, Id, 5, null, 0) != 0;

    /// <summary>Exit も含めた全部</summary>
    internal Hit[] ReadHits()
    {
        int count = Host.Api->GetHits(World.Ptr, Id, null, 0);
        if (count <= 0) { return []; }
        var data = new HitData[count];
        fixed (HitData* p = data) { count = Math.Min(count, Host.Api->GetHits(World.Ptr, Id, p, data.Length)); }
        var hits = new Hit[count];
        for (int i = 0; i < count; ++i)
        {
            HitData d = data[i];
            hits[i] = new Hit
            {
                Other = new Entity(World, d.Other),
                Phase = (HitPhase)d.Phase,
                Normal = new Vector3(d.NX, d.NY, d.NZ),
                Point = new Vector3(d.PX, d.PY, d.PZ),
                Depth = d.Depth,
            };
        }
        return hits;
    }

    /// <summary>
    /// Label の文字を書き換えます。Label が無ければ false。
    /// </summary>
    /// <remarks>中身は SetComponentJson（JSON を作って渡す）。毎フレーム呼ぶより、値が変わったときだけ呼んでください</remarks>
    public bool SetText(string text) =>
        SetComponentJson("Label", System.Text.Json.JsonSerializer.Serialize(new Dictionary<string, string> { ["text"] = text }));

    /// <summary>
    /// モデルのクリップを流します（Animation 部品が要る）。前の姿勢から fadeSeconds 秒で混ぜます。
    /// 同じクリップなら何もしないので、状態を見て毎回呼んでも頭に戻りません（中で JSON を作るので、変わったときだけ呼ぶと軽い）。
    /// </summary>
    /// <remarks>見た目だけです。技の長さなどはクリップの長さではなく JSON の値で決めます（だから長さや「終わったか」は読めません）。restart で同じクリップを頭から。</remarks>
    public bool PlayAnimation(string clip, float fadeSeconds = 0.2f, bool loop = true, float speed = 1.0f, bool restart = false) =>
        SetComponentJson("Animation", System.Text.Json.JsonSerializer.Serialize(new Dictionary<string, object>
        {
            ["clip"] = clip, ["fadeSeconds"] = fadeSeconds, ["loop"] = loop, ["speed"] = speed, ["restart"] = restart,
        }));

    /// <summary>rootJoint の骨から先（上半身）だけ別のクリップを流します（走りながら撃つ）</summary>
    public bool PlayUpperAnimation(string clip, string rootJoint, float fadeSeconds = 0.1f, bool loop = false, bool restart = false) =>
        SetComponentJson("Animation", System.Text.Json.JsonSerializer.Serialize(new Dictionary<string, object>
        {
            ["upperClip"] = clip, ["upperRoot"] = rootJoint, ["upperFadeSeconds"] = fadeSeconds, ["upperLoop"] = loop, ["upperRestart"] = restart,
        }));

    /// <summary>上半身のクリップをやめて、全身のクリップへ fadeSeconds 秒で戻します</summary>
    public bool StopUpperAnimation(float fadeSeconds = 0.2f) =>
        SetComponentJson("Animation", System.Text.Json.JsonSerializer.Serialize(new Dictionary<string, object>
        {
            ["upperClip"] = "", ["upperFadeSeconds"] = fadeSeconds,
        }));

    /// <summary>JSON で書きます（書いたキーだけ変わる）。部品が無ければ false</summary>
    public bool SetComponentJson(string component, string json)
    {
        fixed (byte* n = Utf8.Z(component))
        fixed (byte* j = Utf8.Z(json))
        {
            return Host.Api->SetComponentJson(World.Ptr, Id, n, j) != 0;
        }
    }
}

/// <summary>
/// 歩く物の体（CharacterBody 部品）。重力・床・壁・坂・段差は体が解くので、Transform を直接書かずにここへ頼みます。
/// </summary>
public readonly unsafe struct CharacterBody
{
    readonly Entity entity_;
    internal CharacterBody(Entity entity) { entity_ = entity; }

    CharacterData Read()
    {
        CharacterData d = default;
        Host.Api->GetCharacter(entity_.World.Ptr, entity_.Id, &d);
        return d;
    }

    /// <summary>この更新だけ、この速さ（m/秒）で動きます（歩き・踏み込み）。動かしたい間、更新ごとに呼びます</summary>
    public void Move(Vector3 velocity) => Host.Api->MoveCharacter(entity_.World.Ptr, entity_.Id, velocity.X, velocity.Y, velocity.Z);

    /// <summary>残り続ける勢い（m/秒）。上向きがジャンプ、横がノックバック。重力と drag が効きます。保存されません</summary>
    public Vector3 Velocity
    {
        get
        {
            CharacterData d = Read();
            return new Vector3(d.VX, d.VY, d.VZ);
        }
    }

    public void SetVelocity(Vector3 velocity) => Host.Api->SetCharacterVelocity(entity_.World.Ptr, entity_.Id, velocity.X, velocity.Y, velocity.Z);

    /// <summary>前の更新の終わりに床に立っていたか</summary>
    public bool IsGrounded => Read().Grounded != 0;

    /// <summary>立っている床の向き（長さ1）。立っていなければ真上</summary>
    public Vector3 GroundNormal
    {
        get
        {
            CharacterData d = Read();
            return new Vector3(d.NX, d.NY, d.NZ);
        }
    }
}

/// <summary>光線の当たり</summary>
public readonly struct RayHit
{
    public Entity Entity { get; init; }
    public Vector3 Point { get; init; }
    /// <summary>当たった面の外向き（長さ1）。始点が形の中なら光線の逆</summary>
    public Vector3 Normal { get; init; }
    /// <summary>始点からの距離。始点が形の中なら 0</summary>
    public float Distance { get; init; }
}

/// <summary>
/// Collider に問い合わせます（接地・視線・ロックオン・範囲攻撃）。Update の間だけ有効です。
/// </summary>
/// <remarks>
/// - 見るのは**前の Collision の形**です（OnHit* と同じ時点）。出した直後の物と、enabled が false の物は当たりません。
/// - 当たるのは Collider だけで、モデルの三角形は見ません。
/// - layers は調べる層の名前を "," で区切ったもの（"Wall,Enemy"）。空なら全部。
/// </remarks>
public static class Physics
{
    /// <summary>いちばん近い当たり。無ければ null</summary>
    /// <param name="ignore">除く物（自分の Collider に当たらないように）</param>
    public static unsafe RayHit? Raycast(Vector3 origin, Vector3 direction, float maxDistance, string layers = "", Entity? ignore = null)
    {
        if (Time.CurrentWorld == 0) { return null; }
        float* o = stackalloc float[3] { origin.X, origin.Y, origin.Z };
        float* d = stackalloc float[3] { direction.X, direction.Y, direction.Z };
        RayHitData hit;
        fixed (byte* l = Utf8.Z(layers))
        {
            if (Host.Api->Raycast(Time.CurrentWorld, o, d, maxDistance, l, ignore?.Id ?? 0, &hit) == 0) { return null; }
        }
        return new RayHit
        {
            Entity = new Entity(new World(Time.CurrentWorld), hit.Entity),
            Point = new Vector3(hit.PX, hit.PY, hit.PZ),
            Normal = new Vector3(hit.NX, hit.NY, hit.NZ),
            Distance = hit.Distance,
        };
    }

    /// <summary>球に重なっている物（作った順）</summary>
    public static unsafe Entity[] OverlapSphere(Vector3 center, float radius, string layers = "", Entity? ignore = null)
    {
        if (Time.CurrentWorld == 0) { return []; }
        float* c = stackalloc float[3] { center.X, center.Y, center.Z };
        fixed (byte* l = Utf8.Z(layers))
        {
            ulong skip = ignore?.Id ?? 0;
            int count = Host.Api->OverlapSphere(Time.CurrentWorld, c, radius, l, skip, null, 0);
            if (count <= 0) { return []; }
            var ids = new ulong[count];
            fixed (ulong* p = ids) { count = Math.Min(count, Host.Api->OverlapSphere(Time.CurrentWorld, c, radius, l, skip, p, count)); }
            var world = new World(Time.CurrentWorld);
            var entities = new Entity[count];
            for (int i = 0; i < count; ++i) { entities[i] = new Entity(world, ids[i]); }
            return entities;
        }
    }
}

public struct Transform
{
    public Vector3 Position;
    /// <summary>回転（クォータニオン）。オイラー角で扱いたいときは <see cref="EulerRadians"/> か <see cref="Rotations"/></summary>
    public Quaternion Rotation;
    public Vector3 Scale;

    /// <summary>ラジアンのオイラー角（X → Y → Z の順に回す。エンジンの JSON・インスペクタと同じ決まり）</summary>
    public Vector3 EulerRadians
    {
        readonly get => Rotations.ToEuler(Rotation);
        set => Rotation = Rotations.FromEuler(value);
    }

    /// <summary>このエンティティの前（ローカルの +Z）がワールドでどちらを向いているか</summary>
    public readonly Vector3 Forward => Rotations.Rotate(Rotation, Vector3.UnitZ);
}

/// <summary>
/// エンジンと同じ決まりのクォータニオンの計算。
/// </summary>
/// <remarks>
/// System.Numerics の Quaternion の掛け算や CreateFromYawPitchRoll は、回す順と向きの決まりがエンジンと違うので、
/// **回転を組み合わせるときはこちらを使ってください。** 「a を回してから b を回す」は <c>Then(a, b)</c>。
/// </remarks>
public static class Rotations
{
    /// <summary>軸の回りに angle ラジアン</summary>
    public static Quaternion AxisAngle(Vector3 axis, float angle)
    {
        Vector3 n = Vector3.Normalize(axis);
        float s = MathF.Sin(angle * 0.5f);
        return new Quaternion(n.X * s, n.Y * s, n.Z * s, MathF.Cos(angle * 0.5f));
    }

    /// <summary>first を回してから second を回す回転</summary>
    public static Quaternion Then(Quaternion first, Quaternion second) => Hamilton(second, first);

    /// <summary>オイラー角（ラジアン）→ 回転。X → Y → Z の順に回す（エンジンの MakeQuaternionFromEuler と同じ）</summary>
    public static Quaternion FromEuler(Vector3 radians)
    {
        Quaternion qx = AxisAngle(Vector3.UnitX, radians.X);
        Quaternion qy = AxisAngle(Vector3.UnitY, radians.Y);
        Quaternion qz = AxisAngle(Vector3.UnitZ, radians.Z);
        return Quaternion.Normalize(Then(Then(qx, qy), qz));
    }

    /// <summary>回転 → オイラー角（ラジアン）。上の逆。Y が ±90度のときは Z を 0 にする</summary>
    public static Vector3 ToEuler(Quaternion q)
    {
        q = Quaternion.Normalize(q);
        // エンジンの MakeRotateMatrix と同じ並びの要素だけを計算する
        float m00 = 1 - 2 * (q.Y * q.Y + q.Z * q.Z);
        float m01 = 2 * (q.X * q.Y + q.W * q.Z);
        float m02 = 2 * (q.X * q.Z - q.W * q.Y);
        float m10 = 2 * (q.X * q.Y - q.W * q.Z);
        float m11 = 1 - 2 * (q.X * q.X + q.Z * q.Z);
        float m12 = 2 * (q.Y * q.Z + q.W * q.X);
        float m22 = 1 - 2 * (q.X * q.X + q.Y * q.Y);
        float sy = Math.Clamp(-m02, -1f, 1f);
        float y = MathF.Asin(sy);
        if (MathF.Abs(sy) < 0.9999f) { return new Vector3(MathF.Atan2(m12, m22), y, MathF.Atan2(m01, m00)); }
        return new Vector3(MathF.Atan2(m10 * sy, m11), y, 0f);
    }

    /// <summary>ベクトルを回す</summary>
    public static Vector3 Rotate(Quaternion q, Vector3 v)
    {
        Quaternion p = new(v.X, v.Y, v.Z, 0f);
        Quaternion r = Hamilton(Hamilton(q, p), Quaternion.Conjugate(q));
        return new Vector3(r.X, r.Y, r.Z);
    }

    /// <summary>ハミルトン積 a * b（エンジンの MyMath::Multiply と同じ式）</summary>
    static Quaternion Hamilton(Quaternion a, Quaternion b) => new(
        a.W * b.X + a.X * b.W + a.Y * b.Z - a.Z * b.Y,
        a.W * b.Y - a.X * b.Z + a.Y * b.W + a.Z * b.X,
        a.W * b.Z + a.X * b.Y - a.Y * b.X + a.Z * b.W,
        a.W * b.W - a.X * b.X - a.Y * b.Y - a.Z * b.Z);
}

public struct InputAction
{
    public bool Down, Pressed, Released, DoubleTap, SingleTap;
    public Vector2 Axis;
    public Vector2 TapDirection;
}

public enum HitPhase { Enter = 0, Stay = 1, Exit = 2 }

/// <summary>Collider の当たり1つ（C++ の CollisionSystem が作る）</summary>
public readonly struct Hit
{
    /// <summary>当たった相手。Exit のときは、もう消えていることがあります</summary>
    public Entity Other { get; init; }
    public HitPhase Phase { get; init; }
    /// <summary>自分を相手から離す向き（長さ1）。のけぞり・押し返しの向きに</summary>
    public Vector3 Normal { get; init; }
    /// <summary>当たった位置（ワールド・だいたい）。火花など見た目に使う。挙動の根拠にしない</summary>
    public Vector3 Point { get; init; }
    /// <summary>めり込みの深さ（押し離す前）。触れているだけなら 0 付近</summary>
    public float Depth { get; init; }
}

internal static class Utf8
{
    /// <summary>終端の 0 付きの UTF-8</summary>
    public static byte[] Z(string s)
    {
        var bytes = new byte[Encoding.UTF8.GetByteCount(s) + 1];
        Encoding.UTF8.GetBytes(s, bytes);
        return bytes;
    }
}
