using System.Numerics;
using System.Reflection;
using System.Text.Json.Nodes;

namespace EwanEngine;

/// <summary>
/// エンティティに付ける C# のコンポーネント（Unity の MonoBehaviour にあたる）。
/// </summary>
/// <remarks>
/// クラスを書くだけで、シーンの JSON に**クラス名**（または [ComponentName] の名前）で書けて、インスペクタにも出ます。
/// <code>"BoxHop": { "jumpSpeed": 0.22 }</code>
///
/// - **保存される値**: public なフィールドと、[SerializeField] を付けたフィールド（[NonSerialized] は除く）。
///   使える型は float / double / int / bool / string / Vector2 / Vector3 / Vector4 / enum。
/// - **保存されない値**（それ以外のフィールド）は、シーンの読み直しやスクリプトの入れ替えで消えます。
/// - Update はシーンの JSON の "systems" に "Behaviours" を並べた位置で、付いている順に呼ばれます。
///   固定の刻みで回ります。動く物は「毎秒の値 × Time.DeltaTime」で進めます（<see cref="Time"/>）。
/// </remarks>
public abstract class Behaviour
{
    // フィールドで持つ（プロパティの戻り値の struct には、Transform の代入ができないため）
    internal Entity entity_;

    /// <summary>付いているエンティティ。Start / Update の間だけ有効です</summary>
    public Entity Entity => entity_;

    public World World => entity_.World;

    /// <summary>付いているエンティティの Transform（コピー）。書き換えたら代入し直してください</summary>
    public Transform Transform
    {
        get => entity_.Transform;
        set => entity_.Transform = value;
    }

    public InputAction Input(string action) => entity_.Input(action);

    /// <summary>最初の Update の直前に1回</summary>
    public virtual void Start() { }

    /// <summary>固定の刻みの更新1回ぶん（進んだ時間は Time.DeltaTime）</summary>
    public virtual void Update() { }

    // ---- 当たり（同じエンティティの Collider。Update の直前に、前の Collision の結果で呼ばれる） ----
    // 当たりを知らされるのは、相手の layer を自分の Collider の hits に書いたときだけです。

    /// <summary>当たり始めた</summary>
    public virtual void OnHitEnter(Hit hit) { }

    /// <summary>当たり続けている（2フレーム目から毎フレーム）</summary>
    public virtual void OnHitStay(Hit hit) { }

    /// <summary>離れた（相手が消えた・判定が切られたときも）</summary>
    public virtual void OnHitExit(Hit hit) { }

    // ---- UI のボタン（Update の直前に、前の更新で押された分が呼ばれる） ----

    /// <summary>
    /// ボタンが押された。押したボタンと、その親・祖先の全部に届く（メニューの親に1本書けば、中のボタンを全部受けられる）。
    /// action はボタンの Button.action、source は押したボタン
    /// </summary>
    public virtual void OnUIAction(string action, Entity source) { }

    internal bool Started;
    internal bool Broken;
}

/// <summary>JSON に書く名前をクラス名から変えたいときに付けます</summary>
[AttributeUsage(AttributeTargets.Class)]
public sealed class ComponentNameAttribute(string name) : Attribute
{
    public string Name { get; } = name;
}

/// <summary>public でないフィールドも保存・インスペクタに出したいときに付けます（Unity と同じ）</summary>
[AttributeUsage(AttributeTargets.Field)]
public sealed class SerializeFieldAttribute : Attribute { }

/// <summary>
/// Behaviour のフィールドと JSON の行き来。型ごとに1回だけ調べて覚えます。
/// </summary>
internal sealed class FieldCodec
{
    enum Kind { Float, Double, Int, Bool, String, Vector2, Vector3, Vector4, Enum }

    readonly List<(FieldInfo Field, Kind Kind)> fields_ = new();

    public FieldCodec(Type type)
    {
        const BindingFlags flags = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
        foreach (FieldInfo f in type.GetFields(flags))
        {
            bool saved = (f.IsPublic || f.IsDefined(typeof(SerializeFieldAttribute)))
                && !f.IsDefined(typeof(NonSerializedAttribute)) && !f.IsInitOnly;
            if (!saved) { continue; }
            Kind? kind = KindOf(f.FieldType);
            if (kind is null)
            {
                Debug.LogError($"[Script] {type.Name}.{f.Name}: type {f.FieldType.Name} cannot be saved and was skipped");
                continue;
            }
            fields_.Add((f, kind.Value));
        }
    }

    static Kind? KindOf(Type t)
    {
        if (t == typeof(float)) { return Kind.Float; }
        if (t == typeof(double)) { return Kind.Double; }
        if (t == typeof(int)) { return Kind.Int; }
        if (t == typeof(bool)) { return Kind.Bool; }
        if (t == typeof(string)) { return Kind.String; }
        if (t == typeof(Vector2)) { return Kind.Vector2; }
        if (t == typeof(Vector3)) { return Kind.Vector3; }
        if (t == typeof(Vector4)) { return Kind.Vector4; }
        if (t.IsEnum) { return Kind.Enum; }
        return null;
    }

    /// <summary>インスペクタに渡す「キー → 型名」（C++ の JsonInspector の決まりに合わせる）</summary>
    public JsonObject Schema()
    {
        var schema = new JsonObject();
        foreach (var (f, kind) in fields_)
        {
            schema[f.Name] = kind switch
            {
                Kind.Float or Kind.Double => "float",
                Kind.Int => "int",
                Kind.Bool => "bool",
                Kind.String or Kind.Enum => "string",
                Kind.Vector2 => "vec2",
                Kind.Vector3 => "vec3",
                _ => "vec4",
            };
        }
        return schema;
    }

    public JsonObject Save(object target)
    {
        var json = new JsonObject();
        foreach (var (f, kind) in fields_)
        {
            object? v = f.GetValue(target);
            json[f.Name] = kind switch
            {
                Kind.Float => JsonValue.Create((float)v!),
                Kind.Double => JsonValue.Create((double)v!),
                Kind.Int => JsonValue.Create((int)v!),
                Kind.Bool => JsonValue.Create((bool)v!),
                Kind.String => JsonValue.Create((string?)v ?? ""),
                Kind.Enum => JsonValue.Create(v!.ToString()),
                Kind.Vector2 => new JsonArray(((Vector2)v!).X, ((Vector2)v!).Y),
                Kind.Vector3 => new JsonArray(((Vector3)v!).X, ((Vector3)v!).Y, ((Vector3)v!).Z),
                _ => new JsonArray(((Vector4)v!).X, ((Vector4)v!).Y, ((Vector4)v!).Z, ((Vector4)v!).W),
            };
        }
        return json;
    }

    /// <summary>書いてあるキーだけ読みます。型が合わない値は飛ばす（既定値のまま）</summary>
    public void Load(object target, JsonObject json)
    {
        foreach (var (f, kind) in fields_)
        {
            if (!json.TryGetPropertyValue(f.Name, out JsonNode? node) || node is null) { continue; }
            try
            {
                object? value = kind switch
                {
                    Kind.Float => node.GetValue<float>(),
                    Kind.Double => node.GetValue<double>(),
                    Kind.Int => (int)node.GetValue<double>(),
                    Kind.Bool => node.GetValue<bool>(),
                    Kind.String => node.GetValue<string>(),
                    Kind.Enum => Enum.Parse(f.FieldType, node.GetValue<string>()),
                    Kind.Vector2 => new Vector2(F(node, 0), F(node, 1)),
                    Kind.Vector3 => new Vector3(F(node, 0), F(node, 1), F(node, 2)),
                    _ => new Vector4(F(node, 0), F(node, 1), F(node, 2), F(node, 3)),
                };
                f.SetValue(target, value);
            }
            catch (Exception e)
            {
                Debug.LogError($"[Script] {target.GetType().Name}.{f.Name}: cannot read {node.ToJsonString()} ({e.Message})");
            }
        }
    }

    static float F(JsonNode node, int i) => node.AsArray()[i]!.GetValue<float>();
}
