using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// まっすぐ飛ぶ弾。何かに当たるか、寿命が尽きたら消える。当たった相手が Collectible なら一緒に消す。
/// bounces があれば、bounceLayer の物には、その回数だけ跳ね返る（次に当たったら消える）。跳ねるごとに強くなる（Power）。
/// SplitWall の壁で跳ねると扇に分かれ、PierceWall の壁で跳ねると貫通になる（敵と盾（Shield）をすり抜ける）。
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

    /// <summary>当たった敵（Enemy）の体力を減らす量（跳ねる前）</summary>
    public int damage = 10;
    /// <summary>1回跳ねるごとに、強さに掛ける数（1.5 なら 10 → 15 → 23 → 34。四捨五入して整数）</summary>
    public float damageScalePerBounce = 1.5f;
    /// <summary>跳ねた瞬間に、新しい強さを弾の右上に浮かべる文字のプレハブ（PopupText）。空なら出さない</summary>
    public string bounceText = "";
    /// <summary>跳ねた強さの文字を、弾からどれだけずらすか（基準 1920x1080 の画素。右・下が正）</summary>
    public Vector2 bounceTextOffset = new(28.0f, -28.0f);
    /// <summary>1回・2回・3回跳ねたときの色（本体。光は同じ色を glowAlpha の濃さで）。跳ねた瞬間に切り替わる。それより多く跳ねたら 3 の色</summary>
    public Vector4 bounceColor1 = new(0.3f, 0.85f, 1.0f, 1.0f);
    public Vector4 bounceColor2 = new(0.55f, 1.0f, 0.2f, 1.0f);
    public Vector4 bounceColor3 = new(1.0f, 0.2f, 0.75f, 1.0f);
    /// <summary>1回・2回・3回跳ねた後の尾のエフェクト（色を bounceColor に合わせた物）。空なら尾を替えない</summary>
    public string bounceTrail1 = "shot_trail_1";
    public string bounceTrail2 = "shot_trail_2";
    public string bounceTrail3 = "shot_trail_3";
    /// <summary>1回・2回・3回跳ねた弾が当たった所に出すエフェクト。跳ねた所には跳ねた後の色で出る。空なら hitEffect</summary>
    public string bounceHitEffect1 = "hit_spark_1";
    public string bounceHitEffect2 = "hit_spark_2";
    public string bounceHitEffect3 = "hit_spark_3";
    /// <summary>光（子の glowName）の濃さ（色の4つ目）</summary>
    public float glowAlpha = 0.6f;
    /// <summary>跳ね切ったときの光の大きさ（元の何倍か）</summary>
    public float poweredGlowScale = 2.0f;
    /// <summary>強さを見せる子の名前（プレハブの中の名前）。空なら見せない</summary>
    public string glowName = "Glow";
    /// <summary>跳ね返る回数。0 なら跳ねない</summary>
    public int bounces = 0;
    /// <summary>跳ね返る相手の層（Collider の layer）。それ以外に当たったら、何回目でも消える</summary>
    public string bounceLayer = "wall";
    /// <summary>弾の半径（m）。壁に触れる所まで戻すのに使う（Collider の radius × scale）</summary>
    public float bounceRadius = 0.15f;
    /// <summary>出た所から、これだけ手前までは壁が無い（撃った人の中心まで。Shooter の muzzle）。壁に張り付いて撃つと、弾は壁の中に出るため</summary>
    public float startBack = 0.8f;

    /// <summary>出てからの秒（分かれた弾は元の弾から引き継ぐ。保存する）</summary>
    [SerializeField] float age;
    /// <summary>跳ね返った回数（分かれた弾は元の弾から引き継ぐ。保存する）</summary>
    [SerializeField] int bounced;
    /// <summary>見た目（色・尾・光）を何回目の跳ねまで合わせたか。分かれた弾は最初の更新で合わせる</summary>
    [SerializeField] int shownBounced;
    /// <summary>出てから（跳ねてから）飛んだ距離。光線を、壁の無かった所から撃つため</summary>
    float travelled;
    /// <summary>この更新でもう跳ねた（角で2枚の壁に同時に当たったとき用）</summary>
    bool justBounced;

    /// <summary>分ける壁（SplitWall）で跳ねたときに足す弾のプレハブ（ふつうは自分のプレハブ）。空なら分かれない</summary>
    public string splitPrefab = "";
    /// <summary>もう分かれた（分かれて出た弾も、元の弾も）。分かれた弾はもう分かれない（3 → 9 → 27 と増えないように）</summary>
    [SerializeField] bool split;
    /// <summary>分かれて出た所の壁の名前。出た瞬間は壁に触れているので、その壁から離れていく間は当たったことにしない</summary>
    [SerializeField] string splitFrom = "";

    /// <summary>貫通の目印の子の名前（プレハブの中の名前。ふだんは大きさ 0 で隠してある）。空なら目印を出さない</summary>
    public string pierceMarkName = "Spike";
    /// <summary>貫通のとき、目印の子をこの大きさにする（弾の大きさに対して。前後に長い槍の形）</summary>
    public Vector3 pierceMarkScale = new(0.45f, 0.45f, 4.0f);
    /// <summary>貫通している（PierceWall で跳ねたら true。消えるまで続く。分かれた弾は引き継ぐ。保存する）</summary>
    [SerializeField] bool pierce;
    /// <summary>見た目を貫通に合わせたか</summary>
    [SerializeField] bool shownPierce;
    /// <summary>貫通で、もう体力を減らした敵（同じ敵には1回だけ）</summary>
    readonly HashSet<ulong> pierced = new();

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
        // 分かれて出た弾は、出た所の壁に触れている。その壁から離れていく間は当たりではない
        if (splitFrom.Length > 0 && hit.Other.Name == splitFrom && Vector3.Dot(Transform.Forward, hit.Normal) >= 0.0f) { return; }
        if (pierce && PassThrough(hit)) { return; }
        // 先に跳ねる（跳ねたら色が変わるので、火花は跳ねた後の色で出る）
        bool bouncedNow = TryBounce(hit);
        string effect = HitEffectName();
        if (effect.Length > 0) { Effect.Play(effect, hit.Point); }
        if (hitSound.Length > 0) { Audio.Play(hitSound, hit.Point); }
        // 当たった手応え: カメラを少しだけ揺らす（見た目だけ。本当の時間で消える）
        if(hitShake > 0.0f) { Camera.Shake(hitShake, 0.2f); }
        if (bouncedNow) { return; }
        if (hit.Other.GetComponent<Enemy>() is Enemy target) { Hurt(target, Power); }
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

    /// <summary>
    /// 貫通の弾が、すり抜ける相手なら true（消えない・跳ねない）。盾（Shield）は何もせずに抜ける。
    /// 敵は、そのときの強さで体力を減らして抜ける（同じ敵には1回だけ）。
    /// </summary>
    bool PassThrough(Hit hit)
    {
        if (hit.Other.GetComponent<Shield>() is not null) { return true; }
        if (hit.Other.GetComponent<Enemy>() is not Enemy enemy) { return false; }
        if (!pierced.Add(hit.Other.Id)) { return true; }
        string effect = HitEffectName();
        if (effect.Length > 0) { Effect.Play(effect, hit.Point); }
        if (hitSound.Length > 0) { Audio.Play(hitSound, hit.Point); }
        if (hitShake > 0.0f) { Camera.Shake(hitShake, 0.2f); }
        Debug.Log($"[Sandbox] {Entity.Name} pierced {hit.Other.Name} ({Power})");
        Hurt(enemy, Power);
        return true;
    }

    /// <summary>敵の体力を減らし、減った分だけ必殺技のゲージ（TwinBeam）を溜める</summary>
    void Hurt(Enemy enemy, int power)
    {
        int before = Math.Max(enemy.hp, 0);
        enemy.TakeDamage(power);
        TwinBeam.Charge(World, before - Math.Max(enemy.hp, 0));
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
        if (WallRay(origin, forward, back + bounceRadius * 4.0f) is (RayHit ray, float rayDistance))
        {
            distance = rayDistance;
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
        // 貫通の壁で跳ねたら貫通になる（分かれるより先に。分かれた弾が引き継ぐため）
        if (!pierce && hit.Other.GetComponent<PierceWall>() is not null)
        {
            pierce = true;
            Debug.Log($"[Sandbox] {Entity.Name} pierces from now on ({hit.Other.Name})");
        }
        ShowPower();
        Split(hit.Other, t.Position, reflected, normal);
        // 新しい強さを弾の右上に（色は跳ねた回数の色）。跳ねた所に残って浮く（弾に付いていくと速すぎて読めない）
        PopupText.Spawn(World, bounceText, t.Position, Power.ToString(), bounceTextOffset, ColorFor(bounced));
        return true;
    }

    /// <summary>
    /// 跳ね返す壁への光線。貫通の弾は盾（Shield）を抜けるので、盾は飛ばして先を見る（盾の所で跳ねたことにしないため）。
    /// 距離は origin から。
    /// </summary>
    (RayHit, float)? WallRay(Vector3 origin, Vector3 direction, float maxDistance)
    {
        Entity ignore = Entity;
        float skipped = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            if (Physics.Raycast(origin + direction * skipped, direction, maxDistance - skipped, bounceLayer, ignore) is not RayHit ray) { return null; }
            if (!pierce || ray.Entity.GetComponent<Shield>() is null) { return (ray, skipped + ray.Distance); }
            // 盾の当たった所から、その盾を除いて撃ち直す
            skipped += ray.Distance;
            ignore = ray.Entity;
        }
        return null;
    }

    /// <summary>
    /// 分ける壁（SplitWall）で跳ねたら、跳ねた向きを真ん中に、左右へ扇で弾を足す（自分は真ん中の1発のまま）。
    /// 足した弾は、跳ねた回数（強さ）・残りの跳ねる回数・年齢を引き継ぐ。分かれた弾はもう分かれない。
    /// </summary>
    /// <param name="normal">壁の面の向き（弾の居る側へ）</param>
    void Split(Entity wall, Vector3 position, Vector3 reflected, Vector3 normal)
    {
        if (split || wall.GetComponent<SplitWall>() is not SplitWall rule) { return; }
        split = true;
        if (splitPrefab.Length == 0) { return; }

        for (int i = -rule.perSide; i <= rule.perSide; ++i)
        {
            if (i == 0) { continue; }
            float radians = i * rule.spreadDegrees * (MathF.PI / 180.0f);
            Vector3 direction = Rotations.Rotate(Rotations.AxisAngle(Vector3.UnitY, radians), reflected);
            // 壁の中へ向いた弾は、壁で折り返す（浅い角度で当たると、扇の片側が壁へ潜るため）。跳ねた回数には数えない
            if (Vector3.Dot(direction, normal) < 0.0f) { direction = Vector3.Reflect(direction, normal); }
            Quaternion rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(direction.X, direction.Z));
            // 1歩先に出す（自分はこの後の Update で1歩進むが、足した弾の Behaviour は次の更新から動くため。揃えないと扇が歪む）
            Vector3 start = position + direction * (speed * Time.DeltaTime);
            if (World.Instantiate(splitPrefab, start, rotation) is not Entity shot)
            {
                Debug.LogError($"[Sandbox] Shot: split prefab \"{splitPrefab}\" was not found");
                return;
            }
            // Behaviour は次の更新から動くので、引き継ぐ値は JSON で渡す（保存するフィールドだけが渡せる）
            string piercing = pierce ? "true" : "false";
            shot.SetComponentJson("Shot", FormattableString.Invariant(
                $"{{\"bounced\":{bounced},\"age\":{age},\"pierce\":{piercing},\"split\":true,\"splitFrom\":\"{wall.Name}\"}}"));
            // 見た目は出たフレームから合わせる（Behaviour の最初の更新を待つと、1フレームだけ元の色が見える）
            Paint(shot, bounced, pierce);
            string trail = TrailFor(bounced);
            if (trail.Length > 0) { shot.SetComponentJson("EffectEmitter", $"{{\"effect\":\"{trail}\"}}"); }
        }
        Debug.Log($"[Sandbox] {Entity.Name} split on {wall.Name} into {rule.perSide * 2 + 1}");
    }

    /// <summary>今の強さ（敵の体力を減らす量）。跳ねるごとに damageScalePerBounce 倍（端数は四捨五入）</summary>
    public int Power => (int)MathF.Round(damage * MathF.Pow(damageScalePerBounce, bounced), MidpointRounding.AwayFromZero);

    /// <summary>光の元の大きさ（最初に跳ねたときに覚える）</summary>
    Vector3 glowScale;
    bool glowRead;

    /// <summary>跳ねた回数に合わせて、本体と光の色・光の大きさを変える（見た目だけ）</summary>
    void ShowPower()
    {
        // 色は回数ごとに決めた色へ一気に切り替える（少しずつ混ぜると、何回跳ねたか見分けにくい）
        shownBounced = bounced;
        shownPierce = pierce;
        Paint(Entity, bounced, pierce);
        SwitchTrail(TrailFor(bounced));
        if (glowName.Length == 0 || Entity.FindChild(glowName) is not Entity glow) { return; }

        // 光の大きさは、跳ねるごとに少しずつ大きく（跳ね切ったとき poweredGlowScale 倍）
        if (!glowRead)
        {
            glowScale = glow.Transform.Scale;
            glowRead = true;
        }
        float t = bounces > 0 ? Math.Clamp((float)bounced / bounces, 0.0f, 1.0f) : 1.0f;
        Transform g = glow.Transform;
        g.Scale = glowScale * (1.0f + (poweredGlowScale - 1.0f) * t);
        glow.Transform = g;
    }

    /// <summary>
    /// 弾（自分か、分かれて出した弾）に、跳ねた回数の色（本体・光）と貫通の目印を付ける。
    /// 目印は前後に長い子（槍の形）で、色は本体と同じ（色は跳ねた回数に使っているので、貫通は形で見せる）
    /// </summary>
    void Paint(Entity shot, int count, bool piercing)
    {
        Vector4 color = ColorFor(count);
        SetColor(shot, color);
        if (glowName.Length > 0 && shot.FindChild(glowName) is Entity glow) { SetColor(glow, color with { W = glowAlpha }); }
        if (pierceMarkName.Length == 0 || shot.FindChild(pierceMarkName) is not Entity mark) { return; }
        Transform m = mark.Transform;
        m.Scale = piercing ? pierceMarkScale : Vector3.Zero;
        mark.Transform = m;
        if (piercing) { SetColor(mark, color); }
    }

    /// <summary>跳ねた回数の色（本体）</summary>
    Vector4 ColorFor(int count) => count switch
    {
        1 => bounceColor1,
        2 => bounceColor2,
        _ => bounceColor3,
    };

    /// <summary>跳ねた回数の尾のエフェクト</summary>
    string TrailFor(int count) => count switch
    {
        1 => bounceTrail1,
        2 => bounceTrail2,
        _ => bounceTrail3,
    };

    /// <summary>今の尾を出しているエンティティの名前。空なら自分（プレハブの EffectEmitter）。入れ替えでも続けるため保存する</summary>
    [SerializeField] string trailName = "";

    /// <summary>
    /// 尾を別の色のエフェクトに替える。今の尾は「出すのをやめる」だけにして（出ている粒は寿命まで残る）、新しい尾を自分の子として出す。
    /// EffectEmitter の effect の名前を書き換えると、出ている粒がその場で消えて尾が途切れるため、こうしている。
    /// </summary>
    /// <remarks>子の尾は、弾が消えると一緒に消え、出ていた粒は寿命まで残る（エンジンの決まり）。</remarks>
    void SwitchTrail(string effect)
    {
        if (effect.Length == 0) { return; }
        Entity current = trailName.Length > 0 && World.Find(trailName) is Entity child ? child : Entity;
        // もうその尾を出している（分かれて出た弾は、出たときに自分の EffectEmitter を替えてある）
        if (ReadString(current, "EffectEmitter", "effect") == effect) { return; }
        Effect.Stop(current);

        Transform t = Transform;
        if (Effect.Play(effect, t.Position, t.Rotation) is not Entity trail) { return; }
        trail.SetComponentJson("Transform", $"{{\"parent\":\"{Entity.Name}\",\"position\":[0,0,0],\"rotation\":[0,0,0]}}");
        trailName = trail.Name;
    }

    /// <summary>当たった所に出すエフェクト（今の跳ねた回数の色）</summary>
    string HitEffectName()
    {
        string effect = bounced switch
        {
            0 => hitEffect,
            1 => bounceHitEffect1,
            2 => bounceHitEffect2,
            _ => bounceHitEffect3,
        };
        return effect.Length > 0 ? effect : hitEffect;
    }

    static void SetColor(Entity entity, Vector4 c)
    {
        entity.SetComponentJson("MeshRenderer", FormattableString.Invariant($"{{\"color\":[{c.X},{c.Y},{c.Z},{c.W}]}}"));
    }


    static Vector4 ReadColor(Entity entity)
    {
        string? json = entity.GetComponentJson("MeshRenderer");
        if(json is null || System.Text.Json.Nodes.JsonNode.Parse(json)?["color"] is not System.Text.Json.Nodes.JsonArray a || a.Count < 4) { return Vector4.One; }
        return new Vector4(a[0]!.GetValue<float>(), a[1]!.GetValue<float>(), a[2]!.GetValue<float>(), a[3]!.GetValue<float>());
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
        // 分かれて出た弾は、跳ねた回数と貫通を JSON で貰うので、最初の更新で光の大きさなどを合わせる
        if (shownBounced != bounced || shownPierce != pierce) { ShowPower(); }
        justBounced = false;
        float step = speed * Time.DeltaTime;
        travelled += step;
        Transform t = Transform;
        t.Position += t.Forward * step;
        Transform = t;
    }
}
