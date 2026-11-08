using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>BumpLogger（public なフィールドはインスペクタに出て、シーンに保存される）</summary>
public sealed class BumpLogger : Behaviour
{
    public override void Start()
    {
    }

    public override void Update()
    {
    }

    public override void OnHitEnter(Hit hit)
    {
        Debug.Log($"hit {hit.Other.Name} normal={hit.Normal}");
    }

    public override void OnHitExit(Hit hit)
    {
        Debug.Log($"left {hit.Other.Name}");
    }
}
