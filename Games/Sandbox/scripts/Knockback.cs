using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 吹き飛ばされる側（プレイヤーに付ける）。<see cref="Push"/> で頼まれた速さで、決めた秒だけ動かされる。その間は歩けず、回避も出せない（射撃はできる）。
/// passThrough なら、その間は自分の Collider を切って、雑魚や火球をすり抜ける（当たらない）。
/// 飛ばす側（<see cref="BossBackGuard"/> など）は、行き先から速さと秒を決めて頼むだけ。
/// </summary>
/// <remarks>
/// - 動かすのは CharacterBody の Move（毎更新）。壁と床は体が解くので、壁に当たればそこで止まる（Collider を切っても、体は壁と床を抜けない）。
/// - 歩き（CommandMove の enabled）を止め、終わったら戻す。ただし体力が 0（<see cref="PlayerHealth"/> のゲームオーバー）なら戻さない。
/// - 回避の途中なら回避をやめさせ（<see cref="Dodge.Cancel"/>）、飛ばされている間は出させない（<see cref="Dodge.Blocked"/>）。
/// </remarks>
public sealed class Knockback : Behaviour
{
    /// <summary>飛ばされている間、自分の Collider を切る（雑魚に止められず、雑魚や火球に当たらない）</summary>
    public bool passThrough = true;

    /// <summary>飛ばされる速さ（m/秒。保存する）</summary>
    [SerializeField] Vector3 velocity;
    /// <summary>残りの秒（保存する）</summary>
    [SerializeField] float left;

    /// <summary>飛ばされている最中か</summary>
    public bool IsActive => left > 0.0f;

    /// <summary>velocity（m/秒）で seconds 秒だけ動かす。飛ばされている最中なら頼み直す。from は飛ばした物の名前（ログ用）</summary>
    public void Push(Vector3 push, float seconds, string from)
    {
        if (seconds <= 0.0f) { return; }
        if (Entity.GetComponent<Dodge>() is Dodge dodge)
        {
            dodge.Cancel();
            dodge.Blocked = true;
        }
        Entity.SetComponentJson("CommandMove", "{\"enabled\":false}");
        if (passThrough) { Entity.SetComponentJson("Collider", "{\"enabled\":false}"); }
        velocity = push;
        left = seconds;
        Debug.Log(FormattableString.Invariant($"[Sandbox] Knockback: {Entity.Name} pushed by {from} ({push.X:F1}, {push.Z:F1}) m/s for {seconds:F2} s"));
    }

    public override void Update()
    {
        if (left <= 0.0f) { return; }
        Entity.Character?.Move(velocity);
        left -= Time.DeltaTime;
        if (left <= 0.0f) { End(); }
    }

    void End()
    {
        left = 0.0f;
        if (passThrough) { Entity.SetComponentJson("Collider", "{\"enabled\":true}"); }
        if (Entity.GetComponent<Dodge>() is Dodge dodge) { dodge.Blocked = false; }
        if (Entity.GetComponent<PlayerHealth>()?.IsDead == true) { return; }
        Entity.SetComponentJson("CommandMove", "{\"enabled\":true}");
    }
}
