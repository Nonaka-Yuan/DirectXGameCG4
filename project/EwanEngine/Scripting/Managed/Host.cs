using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Text;
using EwanEngine.Interop;

namespace EwanEngine;

/// <summary>
/// C++ の ScriptHost から呼ばれる入口。ゲームのスクリプトの読み込みと、C# のシステムの出し入れを受け持ちます。
/// </summary>
/// <remarks>
/// **C++ から呼ばれる関数は、例外を外へ出してはいけません**（境目を越えた例外はプロセスごと落ちる）。
/// どれも try で受けてログに出し、失敗の値を返します。
/// </remarks>
public static unsafe class Host
{
    internal static NativeApi* Api;

    static GameLoadContext? context_;
    static readonly List<(string Name, Type Type)> systemTypes_ = new();
    static readonly Dictionary<int, ScriptSystem> systems_ = new();
    static readonly List<(string Name, Type Type, FieldCodec Codec)> componentTypes_ = new();
    static readonly Dictionary<int, (Behaviour Behaviour, FieldCodec Codec)> components_ = new();
    static int nextHandle_ = 1;

    /// <summary>C++ が hostfxr で最初に呼ぶ。引数は NativeApi* と ManagedApi*（公開の型にしないため void* で受ける）</summary>
    [UnmanagedCallersOnly]
    public static int Initialize(void* nativeApi, void* managedApi)
    {
        try
        {
            Api = (NativeApi*)nativeApi;
            var managed = (ManagedApi*)managedApi;
            managed->LoadGame = &LoadGame;
            managed->UnloadGame = &UnloadGame;
            managed->GetSystemCount = &GetSystemCount;
            managed->GetSystemName = &GetSystemName;
            managed->CreateSystem = &CreateSystem;
            managed->DestroySystem = &DestroySystem;
            managed->UpdateSystem = &UpdateSystem;
            managed->DrawSystem = &DrawSystem;
            managed->GetComponentTypeCount = &GetComponentTypeCount;
            managed->GetComponentTypeName = &GetComponentTypeName;
            managed->GetComponentSchema = &GetComponentSchema;
            managed->CreateComponent = &CreateComponent;
            managed->DestroyComponent = &DestroyComponent;
            managed->LoadComponent = &LoadComponent;
            managed->SaveComponent = &SaveComponent;
            managed->UpdateBehaviour = &UpdateBehaviour;
            return 0;
        }
        catch
        {
            return -1;
        }
    }

    /// <summary>ゲームのスクリプトの dll を読みます。前に読んだものは捨てます。成功は 0（失敗は -1）</summary>
    [UnmanagedCallersOnly]
    static int LoadGame(char* path)
    {
        try
        {
            Unload();
            string dllPath = new string(path);
            context_ = new GameLoadContext();
            Assembly assembly = context_.LoadBytes(dllPath);

            foreach (Type type in assembly.GetTypes())
            {
                if (type.IsAbstract) { continue; }
                if (type.IsSubclassOf(typeof(ScriptSystem)))
                {
                    string name = type.GetCustomAttribute<SystemNameAttribute>()?.Name ?? type.Name;
                    systemTypes_.Add((name, type));
                }
                else if (type.IsSubclassOf(typeof(Behaviour)))
                {
                    string name = type.GetCustomAttribute<ComponentNameAttribute>()?.Name ?? type.Name;
                    componentTypes_.Add((name, type, new FieldCodec(type)));
                }
            }
            return 0;
        }
        catch (Exception e)
        {
            Debug.LogError($"[Script] cannot load game scripts: {e}");
            return -1;
        }
    }

    [UnmanagedCallersOnly]
    static void UnloadGame()
    {
        try { Unload(); }
        catch (Exception e) { Debug.LogError($"[Script] unload failed: {e}"); }
    }

    static void Unload()
    {
        // ゲームの型を指しているものは全部ここで手放す（1つでも残ると読み込み口が捨てられない）
        systems_.Clear();
        systemTypes_.Clear();
        components_.Clear();
        componentTypes_.Clear();
        receivesHits_.Clear();
        receivesUIActions_.Clear();
        if (context_ is null) { return; }
        WeakReference weak = UnloadContext();
        // 本当に捨てられたか確かめる（どこかに参照が残っていると、古いコードが生き残って入れ替わらない）
        for (int i = 0; weak.IsAlive && i < 10; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        if (weak.IsAlive) { Debug.LogError("[Script] old scripts are still referenced and were not unloaded"); }
    }

    // 別の関数に分けるのは、ここのローカル変数が context_ を掴んだままにならないように
    [MethodImpl(MethodImplOptions.NoInlining)]
    static WeakReference UnloadContext()
    {
        var weak = new WeakReference(context_);
        context_!.Unload();
        context_ = null;
        return weak;
    }

    [UnmanagedCallersOnly]
    static int GetSystemCount() => systemTypes_.Count;

    /// <summary>UTF-8 で書き、必要な長さ（終端なし）を返します</summary>
    [UnmanagedCallersOnly]
    static int GetSystemName(int index, byte* buffer, int size)
    {
        if (index < 0 || index >= systemTypes_.Count) { return -1; }
        return WriteUtf8(systemTypes_[index].Name, buffer, size);
    }

    /// <summary>名前のシステムを作ります。戻り値は C++ が持つ番号（失敗は 0）</summary>
    [UnmanagedCallersOnly]
    static int CreateSystem(byte* nameUtf8)
    {
        try
        {
            string name = Marshal.PtrToStringUTF8((nint)nameUtf8) ?? "";
            foreach (var (n, type) in systemTypes_)
            {
                if (n != name) { continue; }
                var system = (ScriptSystem)Activator.CreateInstance(type)!;
                int handle = nextHandle_++;
                systems_[handle] = system;
                return handle;
            }
            return 0;
        }
        catch (Exception e)
        {
            Debug.LogError($"[Script] cannot create system: {e}");
            return 0;
        }
    }

    [UnmanagedCallersOnly]
    static void DestroySystem(int handle) => systems_.Remove(handle);

    [UnmanagedCallersOnly]
    static void UpdateSystem(int handle, nint world)
    {
        if (!systems_.TryGetValue(handle, out ScriptSystem? system)) { return; }
        Time.CurrentWorld = world;
        try { system.Update(new World(world)); }
        catch (Exception e) { ReportAndStop(handle, system, e); }
    }

    [UnmanagedCallersOnly]
    static void DrawSystem(int handle, nint world)
    {
        if (!systems_.TryGetValue(handle, out ScriptSystem? system)) { return; }
        Time.CurrentWorld = world;
        try { system.Draw(new World(world)); }
        catch (Exception e) { ReportAndStop(handle, system, e); }
    }

    // ---------------- C# の部品（Behaviour） ----------------

    [UnmanagedCallersOnly]
    static int GetComponentTypeCount() => componentTypes_.Count;

    [UnmanagedCallersOnly]
    static int GetComponentTypeName(int index, byte* buffer, int size)
    {
        if (index < 0 || index >= componentTypes_.Count) { return -1; }
        return WriteUtf8(componentTypes_[index].Name, buffer, size);
    }

    [UnmanagedCallersOnly]
    static int GetComponentSchema(int index, byte* buffer, int size)
    {
        if (index < 0 || index >= componentTypes_.Count) { return -1; }
        try { return WriteUtf8(componentTypes_[index].Codec.Schema().ToJsonString(), buffer, size); }
        catch (Exception e) { Debug.LogError($"[Script] schema failed: {e}"); return -1; }
    }

    [UnmanagedCallersOnly]
    static int CreateComponent(byte* nameUtf8)
    {
        try
        {
            string name = Marshal.PtrToStringUTF8((nint)nameUtf8) ?? "";
            foreach (var (n, type, codec) in componentTypes_)
            {
                if (n != name) { continue; }
                var behaviour = (Behaviour)Activator.CreateInstance(type)!;
                int handle = nextHandle_++;
                components_[handle] = (behaviour, codec);
                return handle;
            }
            return 0;
        }
        catch (Exception e)
        {
            Debug.LogError($"[Script] cannot create component: {e}");
            return 0;
        }
    }

    [UnmanagedCallersOnly]
    static void DestroyComponent(int handle) => components_.Remove(handle);

    [UnmanagedCallersOnly]
    static int LoadComponent(int handle, byte* jsonUtf8)
    {
        if (!components_.TryGetValue(handle, out var c)) { return 0; }
        try
        {
            string text = Marshal.PtrToStringUTF8((nint)jsonUtf8) ?? "{}";
            if (System.Text.Json.Nodes.JsonNode.Parse(text) is not System.Text.Json.Nodes.JsonObject json) { return 0; }
            c.Codec.Load(c.Behaviour, json);
            return 1;
        }
        catch (Exception e)
        {
            Debug.LogError($"[Script] {c.Behaviour.GetType().Name}: cannot load {e.Message}");
            return 0;
        }
    }

    [UnmanagedCallersOnly]
    static int SaveComponent(int handle, byte* buffer, int size)
    {
        if (!components_.TryGetValue(handle, out var c)) { return -1; }
        try { return WriteUtf8(c.Codec.Save(c.Behaviour).ToJsonString(), buffer, size); }
        catch (Exception e) { Debug.LogError($"[Script] {c.Behaviour.GetType().Name}: cannot save {e.Message}"); return -1; }
    }

    /// <summary>エンティティに付いた、T にあたる最初の C# の部品。相手の Update がまだでも使えるよう、エンティティを入れてから返す</summary>
    internal static T? FindBehaviour<T>(Entity entity) where T : class
    {
        int count = Api->GetBehaviours(entity.World.Ptr, entity.Id, null, 0);
        if (count <= 0) { return null; }
        var handles = new int[count];
        fixed (int* p = handles) { count = Math.Min(count, Api->GetBehaviours(entity.World.Ptr, entity.Id, p, count)); }
        for (int i = 0; i < count; ++i)
        {
            if (components_.TryGetValue(handles[i], out var c) && c.Behaviour is T match)
            {
                c.Behaviour.entity_ = entity;
                return match;
            }
        }
        return null;
    }

    /// <summary>OnUIAction を書いた型か（書いていない型は、毎フレーム C++ に聞きに行かない）</summary>
    static readonly Dictionary<Type, bool> receivesUIActions_ = new();

    static bool ReceivesUIActions(Type type)
    {
        if (receivesUIActions_.TryGetValue(type, out bool yes)) { return yes; }
        yes = type.GetMethod(nameof(Behaviour.OnUIAction), [typeof(string), typeof(Entity)])?.DeclaringType != typeof(Behaviour);
        receivesUIActions_[type] = yes;
        return yes;
    }

    /// <summary>OnHit* を1つでも書いた型か（書いていない型は、毎フレーム C++ に当たりを聞きに行かない）</summary>
    static readonly Dictionary<Type, bool> receivesHits_ = new();

    static bool ReceivesHits(Type type)
    {
        if (receivesHits_.TryGetValue(type, out bool yes)) { return yes; }
        yes = new[] { nameof(Behaviour.OnHitEnter), nameof(Behaviour.OnHitStay), nameof(Behaviour.OnHitExit) }
            .Any(name => type.GetMethod(name, [typeof(Hit)])?.DeclaringType != typeof(Behaviour));
        receivesHits_[type] = yes;
        return yes;
    }

    [UnmanagedCallersOnly]
    static void UpdateBehaviour(int handle, nint world, ulong entity)
    {
        if (!components_.TryGetValue(handle, out var c) || c.Behaviour.Broken) { return; }
        Behaviour b = c.Behaviour;
        Time.CurrentWorld = world;
        try
        {
            b.entity_ = new Entity(new World(world), entity);
            if (!b.Started)
            {
                b.Started = true;
                b.Start();
            }
            if (ReceivesHits(b.GetType()))
            {
                foreach (Hit hit in b.entity_.ReadHits())
                {
                    switch (hit.Phase)
                    {
                        case HitPhase.Enter: b.OnHitEnter(hit); break;
                        case HitPhase.Stay: b.OnHitStay(hit); break;
                        case HitPhase.Exit: b.OnHitExit(hit); break;
                    }
                }
            }
            if (ReceivesUIActions(b.GetType()))
            {
                foreach ((string action, Entity source) in b.entity_.ReadUIActions()) { b.OnUIAction(action, source); }
            }
            b.Update();
        }
        catch (Exception e)
        {
            // 部品は残す（保存の値は消さない）。止めるのは動きだけ
            Debug.LogError($"[Script] {b.GetType().Name} on entity {entity} threw and was stopped: {e}");
            b.Broken = true;
        }
    }

    /// <summary>例外を出したシステムは止める。毎フレーム同じ例外でログが埋まらないように</summary>
    static void ReportAndStop(int handle, ScriptSystem system, Exception e)
    {
        Debug.LogError($"[Script] {system.GetType().Name} threw and was stopped: {e}");
        systems_.Remove(handle);
    }

    static int WriteUtf8(string s, byte* buffer, int size)
    {
        int length = Encoding.UTF8.GetByteCount(s);
        if (buffer != null && size > 0)
        {
            int written = Encoding.UTF8.GetBytes(s, new Span<byte>(buffer, size - 1));
            buffer[written] = 0;
        }
        return length;
    }

    /// <summary>
    /// ゲームのスクリプトの置き場所。**捨てられる**（isCollectible）ので、作り直せば新しいコードに入れ替わります。
    /// </summary>
    sealed class GameLoadContext() : AssemblyLoadContext("GameScripts", isCollectible: true)
    {
        string directory_ = "";

        /// <summary>ファイルではなく中身のバイト列から読む。ファイルを掴まないので、読んでいる間もビルドし直せる</summary>
        public Assembly LoadBytes(string dllPath)
        {
            directory_ = Path.GetDirectoryName(dllPath) ?? "";
            using var dll = new MemoryStream(File.ReadAllBytes(dllPath));
            string pdbPath = Path.ChangeExtension(dllPath, ".pdb");
            if (File.Exists(pdbPath))
            {
                using var pdb = new MemoryStream(File.ReadAllBytes(pdbPath));
                return LoadFromStream(dll, pdb);
            }
            return LoadFromStream(dll);
        }

        protected override Assembly? Load(AssemblyName name)
        {
            // エンジンの API は、今動いている1つを共有する。ここで別に読むと ScriptSystem が「別の型」になり、
            // ゲームのシステムがエンジンから見えなくなる
            if (name.Name == typeof(ScriptSystem).Assembly.GetName().Name) { return typeof(ScriptSystem).Assembly; }

            // ゲームが使う別の dll（NuGet など）は、同じフォルダにあればここで読む
            string candidate = Path.Combine(directory_, name.Name + ".dll");
            if (File.Exists(candidate))
            {
                using var stream = new MemoryStream(File.ReadAllBytes(candidate));
                return LoadFromStream(stream);
            }
            return null; // それ以外（System.* など）は既定の場所から
        }
    }
}
