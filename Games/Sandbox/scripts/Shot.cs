using EwanEngine;

namespace Sandbox;

/// <summary>
/// まっすぐ飛ぶ弾。何かに当たるか、寿命が尽きたら消える。当たった相手が Collectible なら一緒に消す。
/// </summary>
/// <remarks>
/// プレハブ resources/prefabs/Shot.json に付けてあり、Shooter が World.Instantiate で出す。
/// 当たる相手は Collider の hits（Coin・Wall・Crate）で決まる。弾は速いので Collider は sweep。
/// </remarks>
public sealed class Shot : Behaviour
{
    /// <summary>1秒に進む距離（向いている前へ）</summary>
    public float speed = 36.0f;
    /// <summary>寿命（秒）</summary>
    public float lifeSeconds = 1.5f;

    float age;

    /// <summary>当たった所に出すエフェクト（resources/effects/）。空なら出さない</summary>
    public string hitEffect = "hit_spark";
    /// <summary>当たった所で鳴らす音（resources/sounds/）。空なら鳴らさない</summary>
    public string hitSound = "hit";
    /// <summary>当たったときのカメラの揺れ（強さ 0〜1）。0 なら揺らさない（続けて撃つ弾は 0 に。揺れが足し算で止まらなくなる）</summary>
    public float hitShake = 0.25f;
    /// <summary>取ったときに鳴らす音（画面の音なので場所なし）</summary>
    public string collectSound = "coin";

    public override void OnHitEnter(Hit hit)
    {
        if (hitEffect.Length > 0) { Effect.Play(hitEffect, hit.Point); }
        if (hitSound.Length > 0) { Audio.Play(hitSound, hit.Point); }
        // 当たった手応え: カメラを少しだけ揺らす（見た目だけ。本当の時間で消える）
        if(hitShake > 0.0f) { Camera.Shake(hitShake, 0.2f); }
        if (hit.Other.Has("Collectible"))
        {
            int points = ReadInt(hit.Other, "Collectible", "points");
            Debug.Log($"[Sandbox] {Entity.Name} collected {hit.Other.Name} (+{points})");
            AddScore(points);
            if (collectSound.Length > 0) { Audio.Play(collectSound); }
            hit.Other.Destroy();
        }
        Entity.Destroy();
    }

    /// <summary>ScoreBoard を持つエンティティ全部に点を足す（Behaviour どうしは JSON の値でやり取りする）</summary>
    void AddScore(int points)
    {
        foreach (Entity board in World.Query("ScoreBoard"))
        {
            int score = ReadInt(board, "ScoreBoard", "score");
            board.SetComponentJson("ScoreBoard", $"{{\"score\":{score + points}}}");
        }
    }

    static int ReadInt(Entity entity, string component, string key)
    {
        string? json = entity.GetComponentJson(component);
        if (json is null) { return 0; }
        return System.Text.Json.Nodes.JsonNode.Parse(json)?[key]?.GetValue<int>() ?? 0;
    }

    public override void Update()
    {
        age += Time.DeltaTime;
        if (age > lifeSeconds)
        {
            Entity.Destroy();
            return;
        }
        Transform t = Transform;
        t.Position += t.Forward * (speed * Time.DeltaTime);
        Transform = t;
    }
}
