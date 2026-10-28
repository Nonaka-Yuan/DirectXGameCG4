using System.Numerics;
using System.Text;
using EwanEngine.Interop;

namespace EwanEngine;

// ゲームのスクリプトが触る API。C++ の World / Entity / コンポーネントを、境目の関数越しに見せます。

/// <summary>
/// C# で書くシステム。シーンの JSON の "systems" に**クラス名**（または [SystemName] の名前）で並べると回ります。
/// </summary>
/// <remarks>
/// C++ の ISystem と同じく、Update 1回が60fps基準の1フレームです。時間は引数にありません。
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

public static class Debug
{
    public static unsafe void Log(string message)
    {
        fixed (byte* p = Utf8.Z(message)) { Host.Api->Log(p); }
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
                Rotation = new Vector3(d.RX, d.RY, d.RZ),
                Scale = new Vector3(d.SX, d.SY, d.SZ),
            };
        }
        set
        {
            var d = new TransformData
            {
                PX = value.Position.X, PY = value.Position.Y, PZ = value.Position.Z,
                RX = value.Rotation.X, RY = value.Rotation.Y, RZ = value.Rotation.Z,
                SX = value.Scale.X, SY = value.Scale.Y, SZ = value.Scale.Z,
            };
            Host.Api->SetTransform(World.Ptr, Id, &d);
        }
    }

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

public struct Transform
{
    public Vector3 Position;
    /// <summary>ラジアン（JSON とインスペクタは度）</summary>
    public Vector3 Rotation;
    public Vector3 Scale;
}

public struct InputAction
{
    public bool Down, Pressed, Released, DoubleTap, SingleTap;
    public Vector2 Axis;
    public Vector2 TapDirection;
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
