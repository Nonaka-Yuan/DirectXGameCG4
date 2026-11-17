using System.Runtime.InteropServices;

namespace EwanEngine.Interop;

// C++ と C# の境目。**ここの並びと型は ScriptInterop.h と1対1です。片方だけ変えると壊れます。**
// 境目を渡るのは int / float / ulong / ポインタだけ。クラスはどちらの側も相手に見せません。

/// <summary>C++ → C# に渡される、C++ の関数の表</summary>
[StructLayout(LayoutKind.Sequential)]
internal unsafe struct NativeApi
{
    public delegate* unmanaged<byte*, void> Log;
    public delegate* unmanaged<nint, int> EntityCount;
    public delegate* unmanaged<nint, int, ulong> EntityAt;
    public delegate* unmanaged<nint, ulong, byte*, int> HasComponent;
    public delegate* unmanaged<nint, ulong, byte*, int, int> GetName;
    public delegate* unmanaged<nint, ulong, TransformData*, int> GetTransform;
    public delegate* unmanaged<nint, ulong, TransformData*, int> SetTransform;
    public delegate* unmanaged<nint, ulong, byte*, ActionData*, int> GetAction;
    public delegate* unmanaged<nint, ulong, byte*, byte*, int, int> GetComponentJson;
    public delegate* unmanaged<nint, ulong, byte*, byte*, int> SetComponentJson;
    public delegate* unmanaged<byte*, void> ReportProblem;
    public delegate* unmanaged<nint, ulong, HitData*, int, int> GetHits;
    public delegate* unmanaged<nint, byte*, TransformData*, ulong> Instantiate;
    public delegate* unmanaged<nint, ulong, int> Destroy;
    public delegate* unmanaged<nint, TimeData*, int> GetTime;
    public delegate* unmanaged<nint, float, void> SetTimeScale;
    public delegate* unmanaged<nint, float, void> HitStop;

    // ---- シーンの切り替えと、シーンをまたいで残る値 ----
    public delegate* unmanaged<byte*, int, int> LoadScene;
    public delegate* unmanaged<byte*, int, int> GetSceneName;
    public delegate* unmanaged<byte*, byte*, int, int> GetGameState;
    public delegate* unmanaged<byte*, byte*, int> SetGameState;
    public delegate* unmanaged<void> ClearGameState;

    // ---- エフェクト ----
    public delegate* unmanaged<nint, byte*, TransformData*, ulong> PlayEffect;
    public delegate* unmanaged<nint, ulong, int> StopEffect;

    // ---- 音 ----
    public delegate* unmanaged<byte*, float*, float, float, uint> PlayAudio;
    public delegate* unmanaged<uint, void> StopAudio;
    public delegate* unmanaged<byte*, float, int> PlayMusic;
    public delegate* unmanaged<float, void> StopMusic;
    public delegate* unmanaged<byte*, float, void> SetAudioGroupVolume;
    public delegate* unmanaged<byte*, float> GetAudioGroupVolume;

    // ---- 部品どうし・探す ----
    public delegate* unmanaged<nint, ulong, int*, int, int> GetBehaviours;
    public delegate* unmanaged<nint, byte*, ulong> FindEntityByName;
    public delegate* unmanaged<nint, ulong, byte*, ulong> FindChild;
    public delegate* unmanaged<nint, ulong, ulong> GetParent;

    // ---- 問い合わせ ----
    public delegate* unmanaged<nint, float*, float*, float, byte*, ulong, RayHitData*, int> Raycast;
    public delegate* unmanaged<nint, float*, float, byte*, ulong, ulong*, int, int> OverlapSphere;

    // ---- AI の入力元 ----
    public delegate* unmanaged<nint, ulong, byte*, int, float, float, int> SetActionSource;

    // ---- CharacterBody ----
    public delegate* unmanaged<nint, ulong, CharacterData*, int> GetCharacter;
    public delegate* unmanaged<nint, ulong, float, float, float, int> SetCharacterVelocity;
    public delegate* unmanaged<nint, ulong, float, float, float, int> MoveCharacter;

    // ---- UI ----
    public delegate* unmanaged<nint, ulong, UIActionData*, int, int> GetUIActions;
    public delegate* unmanaged<nint, ulong, int, byte*, int, int> UICommand;

    // ---- ポストエフェクトの上乗せ ----
    public delegate* unmanaged<nint, byte*, float, float, float*, int> PostKick;
    public delegate* unmanaged<nint, void> ClearPostKicks;

    // ---- カメラ ----
    public delegate* unmanaged<float, float, void> CameraShake;
    public delegate* unmanaged<nint, float*, int> GetCamera;

    // ---- ゲームの流れ ----
    public delegate* unmanaged<byte*, int> ExitScene;
}

/// <summary>C# → C++ に返す、C# の関数の表（Host.Initialize が埋める）</summary>
[StructLayout(LayoutKind.Sequential)]
internal unsafe struct ManagedApi
{
    public delegate* unmanaged<char*, int> LoadGame;
    public delegate* unmanaged<void> UnloadGame;
    public delegate* unmanaged<int> GetSystemCount;
    public delegate* unmanaged<int, byte*, int, int> GetSystemName;
    public delegate* unmanaged<byte*, int> CreateSystem;
    public delegate* unmanaged<int, void> DestroySystem;
    public delegate* unmanaged<int, nint, void> UpdateSystem;
    public delegate* unmanaged<int, nint, void> DrawSystem;

    // ---- C# の部品（Behaviour） ----
    public delegate* unmanaged<int> GetComponentTypeCount;
    public delegate* unmanaged<int, byte*, int, int> GetComponentTypeName;
    /// <summary>キー → 型名の JSON（インスペクタ用）</summary>
    public delegate* unmanaged<int, byte*, int, int> GetComponentSchema;
    public delegate* unmanaged<byte*, int> CreateComponent;
    public delegate* unmanaged<int, void> DestroyComponent;
    public delegate* unmanaged<int, byte*, int> LoadComponent;
    public delegate* unmanaged<int, byte*, int, int> SaveComponent;
    public delegate* unmanaged<int, nint, ulong, void> UpdateBehaviour;
}

[StructLayout(LayoutKind.Sequential)]
internal struct TimeData
{
    public float DeltaTime, UnscaledDeltaTime, FrameDelta, TimeScale;
    public float Time, UnscaledTime;
    public int HitStopped;
}

[StructLayout(LayoutKind.Sequential)]
internal struct TransformData
{
    public float PX, PY, PZ;
    public float QX, QY, QZ, QW;
    public float SX, SY, SZ;
}

[StructLayout(LayoutKind.Sequential)]
internal struct ActionData
{
    public int Down, Pressed, Released, DoubleTap, SingleTap;
    public float AxisX, AxisY, TapX, TapY;
}

[StructLayout(LayoutKind.Sequential)]
internal struct RayHitData
{
    public ulong Entity;
    public float PX, PY, PZ;
    public float NX, NY, NZ;
    public float Distance;
}

[StructLayout(LayoutKind.Sequential)]
internal struct CharacterData
{
    public float VX, VY, VZ;
    public float NX, NY, NZ;
    public int Grounded;
}

[StructLayout(LayoutKind.Sequential)]
internal unsafe struct UIActionData
{
    public ulong Source;
    public fixed byte Action[64];
}

[StructLayout(LayoutKind.Sequential)]
internal struct HitData
{
    public ulong Other;
    public int Phase;
    public float NX, NY, NZ;
    public float PX, PY, PZ;
    public float Depth;
}
