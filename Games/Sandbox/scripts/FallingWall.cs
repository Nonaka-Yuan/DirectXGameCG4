using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 降ってくる壁。出てから warnSeconds の間は床に影だけを出し、fallSeconds で上から落ちて着地したら壁になる。
/// 着地から lifeSeconds で消える（最後の blinkSeconds は点滅）。
/// </summary>
/// <remarks>
/// プレハブの形: 根（Collider。着地まで enabled は false）・子の Body（見た目の箱）・子の Shadow（床の影の板）。
/// 大きさは size だけに書く（Body・Shadow・Collider の大きさは、ここから毎回作る）。表（StageTimeline）から行ごとに変えられる。
/// 見た目は Body・Shadow を動かすだけで、根は動かさない（当たりと位置の根拠は根）。
/// </remarks>
public sealed class FallingWall : Behaviour
{
    /// <summary>壁の大きさ（m）。x が長さ・y が高さ・z が厚さ</summary>
    public Vector3 size = new(6.0f, 1.0f, 0.5f);
    /// <summary>影を出してから落ち始めるまで（秒）</summary>
    public float warnSeconds = 1.0f;
    /// <summary>落ちるのにかかる秒</summary>
    public float fallSeconds = 0.3f;
    /// <summary>落ち始める高さ（着地した所から上へ m）</summary>
    public float fallHeight = 8.0f;
    /// <summary>着地してから消えるまで（秒）</summary>
    public float lifeSeconds = 20.0f;
    /// <summary>消える前に点滅する秒</summary>
    public float blinkSeconds = 2.0f;
    /// <summary>点滅で、見える・見えないを切り替える間隔（秒）</summary>
    public float blinkIntervalSeconds = 0.1f;
    /// <summary>落ちる直前の影の濃さ（0〜1）。出た瞬間は 0 から、だんだん濃く</summary>
    public float shadowAlpha = 0.5f;
    /// <summary>着地したとき、この距離（m・壁の面から）に体の中心がある物を、壁の外へ押し出す（プレイヤーの箱の角まで 0.71）</summary>
    public float pushRadius = 0.75f;
    /// <summary>着地で少しだけカメラを揺らす強さ（0 なら揺らさない）</summary>
    public float landShake = 0.15f;
    public string bodyName = "Body";
    public string shadowName = "Shadow";

    /// <summary>出てからの秒（入れ替えでも続きから。保存する）</summary>
    [SerializeField] float age;
    /// <summary>着地したか（入れ替えでも、もう一度押し出さない。保存する）</summary>
    [SerializeField] bool landed;
    /// <summary>今の影の濃さ（-1 はまだ書いていない）</summary>
    float shownAlpha = -1.0f;

    /// <summary>出てから消えるまでの秒（影を出す間＋落ちる間＋着地から消えるまで）</summary>
    public float TotalSeconds => warnSeconds + fallSeconds + lifeSeconds;

    /// <summary>y 軸の周りに yawDegrees 回したとき、真ん中から x の向きにどこまで届くか（m。長さと厚みの両方から）</summary>
    public float HalfExtentX(float yawDegrees)
    {
        float r = yawDegrees * (MathF.PI / 180.0f);
        return size.X * 0.5f * MathF.Abs(MathF.Cos(r)) + size.Z * 0.5f * MathF.Abs(MathF.Sin(r));
    }

    public override void Update()
    {
        age += Time.DeltaTime;
        float landAt = warnSeconds + fallSeconds;
        Entity? body = Entity.FindChild(bodyName);
        Entity? shadow = Entity.FindChild(shadowName);

        if (age < warnSeconds)
        {
            // 影だけ。だんだん濃く
            SetBody(body, visible: false, height: fallHeight);
            SetShadow(shadow, shadowAlpha * age / warnSeconds);
            return;
        }
        if (age < landAt)
        {
            // 落ちる（だんだん速く）
            float p = (age - warnSeconds) / fallSeconds;
            SetBody(body, visible: true, height: fallHeight * (1.0f - p * p));
            SetShadow(shadow, shadowAlpha);
            return;
        }
        if (!landed)
        {
            landed = true;
            Land();
        }

        float left = landAt + lifeSeconds - age;
        if (left <= 0.0f)
        {
            Entity.Destroy();
            return;
        }
        // 最後の blinkSeconds は点滅（見た目だけ。当たりは消えるまで残る）
        bool visible = left > blinkSeconds || (int)(left / blinkIntervalSeconds) % 2 == 0;
        SetBody(body, visible, height: 0.0f);
        SetShadow(shadow, 0.0f);
    }

    /// <summary>当たりを入れて、重なっている物を押し出す</summary>
    void Land()
    {
        string collider = FormattableString.Invariant(
            $"{{\"enabled\":true,\"size\":[{size.X},{size.Y},{size.Z}],\"center\":[0,{size.Y * 0.5f},0]}}");
        Entity.SetComponentJson("Collider", collider);
        foreach (Entity e in World.Query("CharacterBody")) { PushOut(e); }
        foreach (Entity e in World.Query("Enemy"))
        {
            // ボスは大きく、壁をすり抜けて進むので押し出さない
            if (!e.Has("Boss")) { PushOut(e); }
        }
        if (landShake > 0.0f) { Camera.Shake(landShake, 0.15f); }
    }

    /// <summary>
    /// 壁の厚みの向き（ローカルの z）で、今居る側へ押し出す。重なっていない物は動かさない。
    /// 先に動かすのは、solid で動かない壁と重なった CharacterBody が、下へ押されて床を抜けるため（⑥で見つけた）
    /// </summary>
    void PushOut(Entity e)
    {
        Transform wall = Transform;
        Transform t = e.Transform;
        Vector3 local = Rotations.Rotate(Quaternion.Conjugate(wall.Rotation), t.Position - wall.Position);
        float halfLength = size.X * 0.5f + pushRadius;
        float halfThick = size.Z * 0.5f + pushRadius;
        if (MathF.Abs(local.X) >= halfLength || MathF.Abs(local.Z) >= halfThick) { return; }

        local.Z = local.Z >= 0.0f ? halfThick : -halfThick;
        Vector3 pushed = wall.Position + Rotations.Rotate(wall.Rotation, local);
        t.Position = new Vector3(pushed.X, t.Position.Y, pushed.Z);
        e.Transform = t;
        Debug.Log($"[Sandbox] FallingWall: pushed {e.Name} out of {Entity.Name}");
    }

    /// <summary>Body を、着地した所から height だけ上に置く。見せないときは大きさ 0</summary>
    void SetBody(Entity? body, bool visible, float height)
    {
        if (body is not Entity b) { return; }
        Transform t = b.Transform;
        t.Position = new Vector3(0.0f, size.Y * 0.5f + height, 0.0f);
        t.Scale = visible ? size : Vector3.Zero;
        b.Transform = t;
    }

    /// <summary>影の濃さ。0 なら見せない（大きさ 0）</summary>
    void SetShadow(Entity? shadow, float alpha)
    {
        // 色は JSON で書き換えるので、変わったときだけ
        if (shadow is not Entity s || alpha == shownAlpha) { return; }
        shownAlpha = alpha;
        Transform t = s.Transform;
        t.Position = new Vector3(0.0f, 0.01f, 0.0f);
        t.Scale = alpha > 0.0f ? new Vector3(size.X, 0.02f, size.Z) : Vector3.Zero;
        s.Transform = t;
        s.SetComponentJson("MeshRenderer", FormattableString.Invariant($"{{\"color\":[0,0,0,{alpha}]}}"));
    }
}
