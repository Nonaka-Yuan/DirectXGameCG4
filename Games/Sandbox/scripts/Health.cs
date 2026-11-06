using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 攻撃を受ける側。値は当てた側（MoveRunner）が JSON で書き換え、ここはそれを読んで動く。
/// </summary>
public sealed class Health : Behaviour
{
    public float hp = 300.0f;
    /// <summary>のけぞりの残り（フレーム）。当てた側が書く</summary>
    public float stunFrames;
    /// <summary>押される速さ（m/秒）。当てた側が書く</summary>
    public float knockX;
    public float knockZ;
    /// <summary>のけぞりの間に、押される勢いが 1 秒に失う割合</summary>
    public float knockDrag = 6.0f;
    public string idleClip = "Idle";
    public string hitClip = "Hit";
    /// <summary>体力を出す Label のエンティティの名前。空なら出さない</summary>
    public string label = "";

    float lastStun;
    float shownHp = float.NaN;

    public override void Update()
    {
        if (hp != shownHp)
        {
            shownHp = hp;
            ShowHp();
        }

        // 増えていたら、当てられたばかり（のけぞりを頭から）
        if (stunFrames > lastStun) { Entity.PlayAnimation(hitClip, 0.03f, loop: false, restart: true); }

        if (stunFrames > 0.0f)
        {
            stunFrames = Math.Max(0.0f, stunFrames - Time.FrameDelta);
            Transform t = Transform;
            t.Position += new Vector3(knockX, 0.0f, knockZ) * Time.DeltaTime;
            Transform = t;
            float keep = Math.Max(0.0f, 1.0f - knockDrag * Time.DeltaTime);
            knockX *= keep;
            knockZ *= keep;
            if (stunFrames <= 0.0f) { Entity.PlayAnimation(idleClip, 0.15f); }
        }
        lastStun = stunFrames;
    }

    void ShowHp()
    {
        if (label.Length == 0) { return; }
        foreach (Entity e in World.Query("Label"))
        {
            if (e.Name == label) { e.SetText($"HP {Math.Max(0.0f, hp):0}"); }
        }
    }
}
