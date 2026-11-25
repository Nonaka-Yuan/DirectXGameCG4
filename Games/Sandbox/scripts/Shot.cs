using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// まっすぐ飛ぶ弾。何かに当たるか、寿命が尽きたら消える。当たった相手が Collectible なら一緒に消す。
/// bounces があれば、bounceLayer の物には、その回数だけ跳ね返る（次に当たったら消える）。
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

    /// <summary>当たった敵（Enemy）の体力を減らす量</summary>
    public int damage = 1;
    /// <summary>跳ね返る回数。0 なら跳ねない</summary>
    public int bounces = 0;
    /// <summary>跳ね返る相手の層（Collider の layer）。それ以外に当たったら、何回目でも消える</summary>
    public string bounceLayer = "wall";
    /// <summary>弾の半径（m）。壁に触れる所まで戻すのに使う（Collider の radius × scale）</summary>
    public float bounceRadius = 0.15f;
    /// <summary>出た所から、これだけ手前までは壁が無い（撃った人の中心まで。Shooter の muzzle）。壁に張り付いて撃つと、弾は壁の中に出るため</summary>
    public float startBack = 0.8f;

    float age;
    /// <summary>跳ね返った回数</summary>
    int bounced;
    /// <summary>出てから（跳ねてから）飛んだ距離。光線を、壁の無かった所から撃つため</summary>
    float travelled;
    /// <summary>この更新でもう跳ねた（角で2枚の壁に同時に当たったとき用）</summary>
    bool justBounced;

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
        if (TryBounce(hit)) { return; }
        hit.Other.GetComponent<Enemy>()?.TakeDamage(damage);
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

    /// <summary>跳ね返れたら true。跳ねない相手・もう跳ね切ったときは false（消える）</summary>
    bool TryBounce(Hit hit)
    {
        if (bounces <= 0 || ReadString(hit.Other, "Collider", "layer") != bounceLayer) { return false; }
        Transform t = Transform;
        Vector3 forward = t.Forward;
        // 角で2枚の壁に同時に当たったとき: 跳ねたことでもう離れていく壁なら、当たったことにしない
        if (justBounced && Vector3.Dot(forward, hit.Normal) > 0.0f) { return true; }
        if (bounced >= bounces) { return false; }

        // 飛んできた道を、壁の無かった所まで戻って光線を撃ち直す（気づいたときには壁の中に居るので、当たりの位置は根拠にしない）
        float back = travelled + (bounced == 0 ? startBack : 0.0f);
        Vector3 origin = t.Position - forward * back;
        Vector3 normal = hit.Normal;
        float distance = back;
        if (Physics.Raycast(origin, forward, back + bounceRadius * 4.0f, bounceLayer, Entity) is RayHit ray)
        {
            distance = ray.Distance;
            // 角では、知らされた壁より手前に別の壁があることがある。その壁は自分の当たりで跳ねるので、ここでは向きを使わない
            if (ray.Entity.Id == hit.Other.Id) { normal = ray.Normal; }
        }
        // 地面の上だけで跳ねる
        normal.Y = 0.0f;
        if (normal.LengthSquared() < 1e-6f) { return false; }
        normal = Vector3.Normalize(normal);
        float into = -Vector3.Dot(forward, normal);
        if (into < 1e-3f) { return false; }

        // 弾の丸みが壁に触れる所まで戻す（浅い角度ほど手前）。飛んだ分より手前には戻さない
        float stop = Math.Clamp(distance - bounceRadius / into, 0.0f, distance);
        Vector3 reflected = Vector3.Reflect(forward, normal);
        t.Position = origin + forward * stop;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(reflected.X, reflected.Z));
        Transform = t;

        ++bounced;
        travelled = 0.0f;
        justBounced = true;
        return true;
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

    static string? ReadString(Entity entity, string component, string key)
    {
        string? json = entity.GetComponentJson(component);
        return json is null ? null : System.Text.Json.Nodes.JsonNode.Parse(json)?[key]?.GetValue<string>();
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
        justBounced = false;
        float step = speed * Time.DeltaTime;
        travelled += step;
        Transform t = Transform;
        t.Position += t.Forward * step;
        Transform = t;
    }
}
