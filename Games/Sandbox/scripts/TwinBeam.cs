using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 必殺技: 反対向きの2本のビームを、回しながら撃つ。自機の弾が敵に与えたダメージでゲージが溜まり（<see cref="Charge"/>）、
/// 満タンで action を押すと発動する。
/// 溜め（windupSeconds。本当の時間。この間は世界がスロー・寄るカメラ）→ ビーム（turns 回転。1回転 secondsPerTurn 秒）→ 元に戻る。
/// ビームは壁（bounceLayer）でただ跳ね返り、跳ねるごとに強くなる（damage × damageScalePerBounce の跳ねた回数乗）。敵は貫く。
/// </summary>
/// <remarks>
/// - プレイヤーに付ける。発動中も歩ける（CommandMove はそのまま）。ふつうの弾（Shooter）は止める。回避もできる。
/// - ビームは毎フレーム光線を撃って道（折れ線）を求め、細く伸ばした箱（segmentPrefab）を並べて見せる（AimLine と同じ作り）。
///   速く回るので（1回転 0.5 秒なら 1 フレームに 12 度）、当たりは 1 フレームを substeps に分けた角度ごとに光線で調べる（遠くの敵を飛び越さないため）。
///   同じ敵には hitIntervalSeconds に1回だけ（2本がそれぞれ通るたびに当たる）。
/// - 見た目の子（modelName）を1本目のビームの向きへ回し、clip を流す。終わったら idleClip に戻す。
/// - カメラは、溜めの間だけ specialCamera の priority を上げる（切り替えの緩急はそのカメラの blendSeconds、戻りは元のカメラの blendSeconds）。
/// - 時間はゲームの時間（ビーム）と本当の時間（溜め。スローの間も同じ長さ）。同じ入力なら同じ結果（乱数は使わない）。
/// </remarks>
public sealed class TwinBeam : Behaviour
{
    // --- ゲージ ---
    /// <summary>発動する操作の名前（InputCommand）</summary>
    public string action = "Special";
    /// <summary>満タンになるまでのダメージの合計（自機の弾が敵の体力を減らした量）</summary>
    public int chargeMax = 600;
    /// <summary>ゲージの UI の名前（画面に置いた UI）。空なら出さない</summary>
    public string gaugeName = "UISpecial";
    /// <summary>ゲージの塗りの子の名前</summary>
    public string gaugeFillName = "UISpecialFill";
    /// <summary>満タンのときだけ出す UI の名前（「撃てる」の札）。空なら出さない</summary>
    public string readyLabel = "UISpecialReady";
    /// <summary>操作の説明の文字（満タンまでは guideDimColor で暗く、満タンで guideColor にして guideMotion を流す）。空なら触らない</summary>
    public string guideLabel = "UIspecial";
    /// <summary>満タンのときの説明の文字の色</summary>
    public Vector4 guideColor = new(1.0f, 0.85f, 0.2f, 1.0f);
    /// <summary>満タンの間、説明の文字に流し続ける UI の動き（resources/ui/motions/。繰り返す物）。空なら流さない</summary>
    public string guideMotion = "ready_pulse";
    /// <summary>溜まるまでの説明の文字の色（暗く）</summary>
    public Vector4 guideDimColor = new(0.45f, 0.45f, 0.45f, 0.6f);

    // --- 溜め ---
    /// <summary>押してからビームが出るまでの秒（本当の時間。スローでも同じ長さ）</summary>
    public float windupSeconds = 0.6f;
    /// <summary>溜めの間の世界の速さ（1 でそのまま）</summary>
    public float windupTimeScale = 0.25f;
    /// <summary>溜めの間に使うカメラ（プレイヤーに寄る物）。空ならカメラは替えない</summary>
    public string specialCamera = "SpecialCam";
    /// <summary>溜めの間、そのカメラの priority をこの値にする（終わったら 0 に戻す）</summary>
    public int cameraPriority = 10;

    // --- ビーム ---
    /// <summary>何回転するか</summary>
    public float turns = 3.0f;
    /// <summary>1回転の秒</summary>
    public float secondsPerTurn = 0.5f;
    /// <summary>回る向き（上から見て 1 で左回り、-1 で右回り）</summary>
    public float turnDirection = 1.0f;
    /// <summary>何回跳ねる所まで伸ばすか（1本の線の数はこれ + 1）</summary>
    public int maxBounces = 3;
    /// <summary>1本のビームの長さの合計（m）</summary>
    public float maxLength = 60.0f;
    /// <summary>ビームの太さ（m）</summary>
    public float width = 0.7f;
    /// <summary>ビームの高さ（自分の中心から上へ m）。壁（高さ 1 m）と雑魚に当たる高さにする</summary>
    public float beamHeight = 0.3f;
    /// <summary>自分の中心から、どれだけ離して見せ始めるか（当たりは中心から）</summary>
    public float muzzle = 0.6f;
    /// <summary>跳ね返る相手の層</summary>
    public string bounceLayer = "wall";
    /// <summary>ダメージを与える相手の層（貫く）</summary>
    public string hitLayer = "Enemy";
    /// <summary>壁で折り返す所を、壁からどれだけ手前にするか（m）</summary>
    public float bounceRadius = 0.2f;
    /// <summary>跳ねる前のダメージ</summary>
    public int damage = 20;
    /// <summary>1回跳ねるごとに、ダメージに掛ける数（Shot と同じ 1.5）</summary>
    public float damageScalePerBounce = 1.5f;
    /// <summary>同じ敵に続けて当たるまでの秒</summary>
    public float hitIntervalSeconds = 0.1f;
    /// <summary>当たりを調べる角度の細かさ（1 フレームをいくつに分けるか）</summary>
    public int substeps = 6;
    /// <summary>ビームの1本の線のプレハブ（伸ばす箱）</summary>
    public string segmentPrefab = "BeamSegment";
    /// <summary>跳ねる前・1回・2回・3回跳ねた後の色（弾と同じ並び。加算で描くので4つ目は濃さ）</summary>
    public Vector4 color0 = new(1.0f, 0.75f, 0.3f, 1.0f);
    public Vector4 color1 = new(0.3f, 0.85f, 1.0f, 1.0f);
    public Vector4 color2 = new(0.55f, 1.0f, 0.2f, 1.0f);
    public Vector4 color3 = new(1.0f, 0.2f, 0.75f, 1.0f);
    /// <summary>敵に当たった所に出すエフェクト（跳ねる前・1回・2回・3回）</summary>
    public string hitEffect0 = "hit_spark";
    public string hitEffect1 = "hit_spark_1";
    public string hitEffect2 = "hit_spark_2";
    public string hitEffect3 = "hit_spark_3";
    /// <summary>撃ち始めの音とカメラの揺れ</summary>
    public string fireSound = "beam";
    /// <summary>発動した瞬間（溜めの始まり）の音</summary>
    public string windupSound = "charge";
    /// <summary>ゲージが満タンになったときの音（場所なし）</summary>
    public string readySound = "ui_decide";
    public float fireShake = 0.6f;

    // --- 見た目 ---
    /// <summary>ビームの向きへ回す見た目の子の名前。空なら回さない</summary>
    public string modelName = "PlayerModel";
    /// <summary>見た目の前（+Z）を、1本目のビームの向きからさらに何度回すか（構えの向きに合わせる）</summary>
    public float modelYawOffsetDegrees = 0.0f;
    /// <summary>発動中に見た目の子に流すクリップ（ループ）。空なら流さない</summary>
    public string clip = "TwinShot";
    /// <summary>終わったら戻すクリップ（ループ）</summary>
    public string idleClip = "Shot";

    /// <summary>溜まったダメージ（保存する）</summary>
    [SerializeField] int charge;
    /// <summary>今の段階（"" = していない・"windup" = 溜め・"beam" = 撃っている。保存する）</summary>
    [SerializeField] string phase = "";
    /// <summary>今の段階に入ってからの秒（溜めは本当の時間、ビームはゲームの時間）</summary>
    [SerializeField] float phaseTime;
    /// <summary>1本目のビームの最初の向き（ラジアン。押したときの前）</summary>
    [SerializeField] float startYaw;
    /// <summary>出した線の名前（"," 区切り。入れ替えでも同じ物を使う）</summary>
    [SerializeField] string segmentNames = "";

    readonly List<Entity> segments = new();
    /// <summary>敵ごとに最後に当てた時刻（phaseTime）</summary>
    readonly Dictionary<ulong, float> lastHit = new();
    float shownGauge = -1.0f;
    bool? shownReady;

    /// <summary>発動中か（溜めも含む）</summary>
    public bool IsActive => phase.Length > 0;
    /// <summary>ゲージが満タンか</summary>
    public bool IsReady => charge >= chargeMax;

    /// <summary>
    /// 自機の弾が敵の体力を減らしたら呼ぶ（Shot）。場面の TwinBeam 全部のゲージに足す（プレイヤーは1人の前提）。
    /// 発動中に与えたダメージでは溜めない（撃ち終わったらまた最初から）。
    /// </summary>
    public static void Charge(World world, int amount)
    {
        if (amount <= 0) { return; }
        foreach (Entity entity in world.Query("TwinBeam"))
        {
            if (entity.GetComponent<TwinBeam>() is TwinBeam beam && !beam.IsActive)
            {
                beam.charge = Math.Min(beam.chargeMax, beam.charge + amount);
            }
        }
    }

    public override void Update()
    {
        switch (phase)
        {
            case "windup": UpdateWindup(); break;
            case "beam": UpdateBeam(); break;
            default:
                if (IsReady && Input(action).Pressed && !IsDown()) { Begin(); }
                break;
        }
        ShowGauge();
    }

    // ===== 段階 =====

    /// <summary>発動: ゲージを空にし、スローにしてカメラを寄せ、構えのクリップを流す</summary>
    void Begin()
    {
        charge = 0;
        phase = "windup";
        phaseTime = 0.0f;
        Vector3 forward = Transform.Forward;
        startYaw = MathF.Atan2(forward.X, forward.Z);
        lastHit.Clear();
        Debug.Log($"[Sandbox] TwinBeam: {Entity.Name} begins");
        Time.TimeScale = windupTimeScale;
        if (windupSound.Length > 0) { Audio.Play(windupSound); }
        SetCamera(cameraPriority);
        Model()?.PlayAnimation(clip, 0.1f, loop: true, restart: true);
        BlockShooter(true);
        FaceModel(startYaw);
    }

    void UpdateWindup()
    {
        BlockShooter(true);
        FaceModel(startYaw);
        if (IsDown()) { End(); return; }
        phaseTime += Time.UnscaledDeltaTime;
        if (phaseTime < windupSeconds) { return; }

        // --- ビームを出す: 時間を戻し、カメラを引く ---
        phase = "beam";
        phaseTime = 0.0f;
        Time.TimeScale = 1.0f;
        SetCamera(0);
        if (fireSound.Length > 0) { Audio.Play(fireSound, Transform.Position); }
        if (fireShake > 0.0f) { Camera.Shake(fireShake, 0.4f); }
        Debug.Log($"[Sandbox] TwinBeam: {Entity.Name} fires");
        UpdateBeam();
    }

    void UpdateBeam()
    {
        BlockShooter(true);
        if (IsDown()) { End(); return; }
        if (!EnsureSegments()) { End(); return; }

        float total = TotalSeconds;
        float from = phaseTime;
        float to = Math.Min(phaseTime + Time.DeltaTime, total);
        Vector3 origin = Transform.Position + new Vector3(0.0f, beamHeight, 0.0f);

        // --- 当たり: 1フレームを細かい角度に分けて調べる（速く回るので遠くの敵を飛び越さない） ---
        int steps = Math.Max(1, substeps);
        for (int s = 1; s <= steps; ++s)
        {
            float t = from + (to - from) * s / steps;
            HitAlong(origin, t);
        }
        phaseTime = to;

        // --- 見た目: 今の角度の道に線を並べる ---
        float yaw = YawAt(phaseTime);
        FaceModel(yaw);
        float w = width * Math.Clamp(Math.Min(phaseTime / 0.08f, (total - phaseTime) / 0.12f), 0.0f, 1.0f);
        int per = Math.Max(maxBounces, 0) + 1;
        for (int b = 0; b < 2; ++b)
        {
            List<(Vector3 From, Vector3 To)> path = Trace(origin, yaw + b * MathF.PI);
            for (int i = 0; i < per; ++i)
            {
                Entity segment = segments[b * per + i];
                if (i < path.Count) { Place(segment, path[i].From, path[i].To, w, i == 0); }
                else { Hide(segment); }
            }
        }

        if (phaseTime >= total) { End(); }
    }

    /// <summary>終わり: 線を消し、見た目とカメラと時間を元に戻す</summary>
    void End()
    {
        Debug.Log($"[Sandbox] TwinBeam: {Entity.Name} ends");
        phase = "";
        phaseTime = 0.0f;
        Time.TimeScale = 1.0f;
        SetCamera(0);
        foreach (Entity segment in segments) { if (segment.IsAlive) { segment.Destroy(); } }
        segments.Clear();
        segmentNames = "";
        BlockShooter(Entity.GetComponent<Dodge>()?.IsDodging ?? false);
        if (Model() is Entity model)
        {
            model.PlayAnimation(idleClip, 0.2f, loop: true);
            // 回避の転がりが回している間は、転がりに任せる
            if (Entity.GetComponent<Dodge>()?.IsDodging != true)
            {
                Transform t = model.Transform;
                t.Rotation = Quaternion.Identity;
                model.Transform = t;
            }
        }
    }

    // ===== ビームの道と当たり =====

    float TotalSeconds => Math.Max(0.0f, turns * secondsPerTurn);

    /// <summary>1本目のビームの、その時刻の向き（ラジアン）</summary>
    float YawAt(float time) =>
        secondsPerTurn > 0.0f ? startYaw + turnDirection * MathF.Tau * (time / secondsPerTurn) : startYaw;

    /// <summary>
    /// yaw の向きへ撃ったビームの道。壁で跳ね返りながら maxBounces 回まで（線の i 番目は i 回跳ねた後）。
    /// 跳ね方は AimLine と同じ（地面の上だけ・壁から bounceRadius 手前で折り返す）。
    /// </summary>
    List<(Vector3 From, Vector3 To)> Trace(Vector3 origin, float yaw)
    {
        var path = new List<(Vector3, Vector3)>();
        Vector3 forward = new(MathF.Sin(yaw), 0.0f, MathF.Cos(yaw));
        float left = maxLength;
        for (int bounce = 0; bounce <= maxBounces && left > 0.0f; ++bounce)
        {
            if (Physics.Raycast(origin, forward, left, bounceLayer, Entity) is not RayHit hit)
            {
                path.Add((origin, origin + forward * left));
                break;
            }
            Vector3 normal = new(hit.Normal.X, 0.0f, hit.Normal.Z);
            float into = normal.LengthSquared() > 1e-6f ? -Vector3.Dot(forward, Vector3.Normalize(normal)) : 0.0f;
            if (into < 1e-3f)
            {
                // 跳ね返せない面（床の上の面など）: そこで止める
                path.Add((origin, origin + forward * hit.Distance));
                break;
            }
            float stop = Math.Clamp(hit.Distance - bounceRadius / into, 0.0f, hit.Distance);
            Vector3 end = origin + forward * stop;
            path.Add((origin, end));
            left -= stop;
            origin = end;
            forward = Vector3.Reflect(forward, Vector3.Normalize(normal));
        }
        return path;
    }

    /// <summary>その時刻の2本のビームの道にいる敵に当てる（敵ごとにいちばん強い線で1回）</summary>
    void HitAlong(Vector3 origin, float time)
    {
        var best = new Dictionary<ulong, (Entity Enemy, int Bounce, Vector3 Point)>();
        float yaw = YawAt(time);
        for (int b = 0; b < 2; ++b)
        {
            List<(Vector3 From, Vector3 To)> path = Trace(origin, yaw + b * MathF.PI);
            for (int i = 0; i < path.Count; ++i)
            {
                foreach ((Entity enemy, Vector3 point) in EnemiesOn(path[i].From, path[i].To))
                {
                    if (!best.TryGetValue(enemy.Id, out var seen) || seen.Bounce < i) { best[enemy.Id] = (enemy, i, point); }
                }
            }
        }
        // 番号の順に当てる（辞書の並びに頼らない。同じ入力なら同じ順）
        foreach (ulong id in best.Keys.OrderBy(k => k))
        {
            if (lastHit.TryGetValue(id, out float last) && time - last < hitIntervalSeconds) { continue; }
            (Entity enemy, int bounce, Vector3 point) = best[id];
            if (!enemy.IsAlive || enemy.GetComponent<Enemy>() is not Enemy target || target.IsDead) { continue; }
            lastHit[id] = time;
            target.TakeDamage(PowerFor(bounce));
            string effect = EffectFor(bounce);
            if (effect.Length > 0) { Effect.Play(effect, point); }
        }
    }

    /// <summary>from から to の線が通る敵（貫く）。光線を、当たった敵を除いて撃ち直していく</summary>
    List<(Entity, Vector3)> EnemiesOn(Vector3 from, Vector3 to)
    {
        var found = new List<(Entity, Vector3)>();
        Vector3 d = to - from;
        float length = d.Length();
        if (length < 1e-4f) { return found; }
        Vector3 dir = d / length;
        float travelled = 0.0f;
        Entity ignore = Entity;
        for (int i = 0; i < 8 && travelled < length; ++i)
        {
            Vector3 start = from + dir * travelled;
            if (Physics.Raycast(start, dir, length - travelled, hitLayer, ignore) is not RayHit hit) { break; }
            if (!found.Exists(f => f.Item1.Id == hit.Entity.Id)) { found.Add((hit.Entity, start + dir * hit.Distance)); }
            travelled += hit.Distance + 0.01f;
            ignore = hit.Entity;
        }
        return found;
    }

    /// <summary>跳ねた回数のダメージ（端数は四捨五入。Shot の Power と同じ式）</summary>
    int PowerFor(int bounced) =>
        (int)MathF.Round(damage * MathF.Pow(damageScalePerBounce, bounced), MidpointRounding.AwayFromZero);

    Vector4 ColorFor(int bounced) => bounced switch { 0 => color0, 1 => color1, 2 => color2, _ => color3 };

    string EffectFor(int bounced) => bounced switch { 0 => hitEffect0, 1 => hitEffect1, 2 => hitEffect2, _ => hitEffect3 };

    // ===== 見た目 =====

    /// <summary>線を from から to へ伸ばす（1本目は muzzle から）</summary>
    void Place(Entity segment, Vector3 from, Vector3 to, float w, bool first)
    {
        Vector3 d = to - from;
        float length = d.Length();
        if (first && length > 1e-4f)
        {
            float skip = Math.Min(muzzle, length);
            from += d / length * skip;
            length -= skip;
        }
        Transform t = segment.Transform;
        if (length < 1e-4f || w <= 0.0f)
        {
            t.Scale = Vector3.Zero;
            segment.Transform = t;
            return;
        }
        t.Position = (from + to) * 0.5f;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(d.X, d.Z));
        t.Scale = new Vector3(w, w, length);
        segment.Transform = t;
    }

    static void Hide(Entity segment)
    {
        Transform t = segment.Transform;
        if (t.Scale == Vector3.Zero) { return; }
        t.Scale = Vector3.Zero;
        segment.Transform = t;
    }

    /// <summary>2本 × (maxBounces + 1) の線をそろえる。色は何回跳ねた後の線かで決まる</summary>
    bool EnsureSegments()
    {
        if (segments.Count == 0 && segmentNames.Length > 0)
        {
            foreach (string name in segmentNames.Split(','))
            {
                if (World.Find(name) is Entity found) { segments.Add(found); }
            }
        }
        int per = Math.Max(maxBounces, 0) + 1;
        if (segments.Count == per * 2 && segments.TrueForAll(s => s.IsAlive)) { return true; }

        foreach (Entity old in segments) { if (old.IsAlive) { old.Destroy(); } }
        segments.Clear();
        for (int i = 0; i < per * 2; ++i)
        {
            if (World.Instantiate(segmentPrefab) is not Entity segment)
            {
                Debug.LogError($"[Sandbox] TwinBeam: prefab \"{segmentPrefab}\" was not found");
                return false;
            }
            Vector4 c = ColorFor(i % per);
            segment.SetComponentJson("MeshRenderer", FormattableString.Invariant($"{{\"color\":[{c.X},{c.Y},{c.Z},{c.W}]}}"));
            segments.Add(segment);
        }
        segmentNames = string.Join(",", segments.Select(s => s.Name));
        return true;
    }

    Entity? Model() => modelName.Length > 0 ? Entity.FindChild(modelName) : null;

    /// <summary>見た目の子を、ワールドの yaw の向きへ（親の向きを打ち消して）回す。回避で転がっている間は触らない</summary>
    void FaceModel(float yaw)
    {
        if (Entity.GetComponent<Dodge>()?.IsDodging == true || Model() is not Entity model) { return; }
        Vector3 forward = Transform.Forward;
        float parentYaw = MathF.Atan2(forward.X, forward.Z);
        float local = yaw - parentYaw + modelYawOffsetDegrees * (MathF.PI / 180.0f);
        Transform t = model.Transform;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, local);
        model.Transform = t;
    }

    void SetCamera(int priority)
    {
        if (specialCamera.Length == 0) { return; }
        if (World.Find(specialCamera) is Entity camera) { camera.SetCameraPriority(priority); }
        else { Debug.LogError($"[Sandbox] TwinBeam: camera \"{specialCamera}\" was not found"); specialCamera = ""; }
    }

    void BlockShooter(bool blocked)
    {
        if (Entity.GetComponent<Shooter>() is Shooter shooter) { shooter.Blocked = blocked; }
    }

    /// <summary>倒れている（PlayerHealth が 0）か</summary>
    bool IsDown() => Entity.GetComponent<PlayerHealth>()?.IsDead == true;

    /// <summary>ゲージの塗りと「撃てる」の札と説明の文字の明るさ（変わったときだけ書く）</summary>
    void ShowGauge()
    {
        float ratio = chargeMax > 0 ? Math.Clamp((float)charge / chargeMax, 0.0f, 1.0f) : 0.0f;
        if (ratio != shownGauge && gaugeName.Length > 0)
        {
            if (World.Find(gaugeFillName) is Entity fill) { fill.SetFill(ratio); }
            shownGauge = ratio;
        }
        bool ready = IsReady && !IsActive && !IsDown();
        if (ready == shownReady) { return; }
        // 溜まった瞬間だけ鳴らす（最初の更新・入れ替えの直後に、もう溜まっていたときは鳴らさない）
        if (ready && shownReady == false && readySound.Length > 0) { Audio.Play(readySound); }
        if (readyLabel.Length > 0 && World.Find(readyLabel) is Entity label)
        {
            if (ready) { label.ShowUI(); } else { label.HideUI(); }
        }
        if (guideLabel.Length > 0 && World.Find(guideLabel) is Entity guide)
        {
            Vector4 c = ready ? guideColor : guideDimColor;
            if (guideMotion.Length > 0)
            {
                if (ready) { guide.PlayUIMotion(guideMotion); } else { guide.StopUIMotion(guideMotion); }
            }
            guide.SetComponentJson("Label", FormattableString.Invariant($"{{\"color\":[{c.X},{c.Y},{c.Z},{c.W}]}}"));
        }
        shownReady = ready;
    }
}
