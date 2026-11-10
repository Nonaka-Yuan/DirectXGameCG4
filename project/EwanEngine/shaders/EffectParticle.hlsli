// GPU で動かす粒（"simulation": "gpu"）の共有の物。コンピュートシェーダと VS が読む。
// **並びは ECS/Effects/EffectGpuParticles.cpp の同じ名前の struct と同じ。片方を変えたらもう片方も**（static_assert で大きさを縛ってある）

// 粒1つ。プールの中で動く
struct Particle
{
    float3 position;
    float age;           // 経過（フレーム）
    float3 direction;    // speed の向き
    float life;          // 寿命（フレーム）
    float3 force;        // 重力などの力で付いた速度（m/秒）
    uint seed;
    float3 worldVelocity;
    uint slot;           // ノードの表の番号
    float3 origin;       // 出た時の親の場所（渦の中心の基準）
    float size;
    float4 color;        // 線形の色 × 明るさ、a は不透明度
    float rotation;      // ラジアン
    float dissolve;
    float2 pad;
    float4 frameRotation; // 出た時の親の向き（クォータニオン）。velocity・風・渦の向きを回す（エフェクトを回すと一緒に回る）
};

// クォータニオンで回す
float3 RotateByQuaternion(float4 q, float3 v)
{
    float3 t = 2.0f * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

// 親の枠（行ベクトルの流儀の行列の行。伸び・縮みが入っている）から、向きだけのクォータニオン。
// 軸の伸びが 0（scale の 0）でも壊れないよう、X と Z から作り直す（Y = Z × X。左手系）
float4 FrameToQuaternion(float3 row0, float3 row2)
{
    float3 x = length(row0) > 1e-6f ? normalize(row0) : float3(1.0f, 0.0f, 0.0f);
    float3 z = row2 - x * dot(row2, x);
    z = length(z) > 1e-6f ? normalize(z) : (abs(x.y) < 0.99f ? normalize(cross(x, float3(0.0f, 1.0f, 0.0f))) : float3(0.0f, 0.0f, 1.0f));
    float3 y = cross(z, x);
    // 列が x, y, z の回転行列 R（R v = v.x x + v.y y + v.z z）
    float r00 = x.x, r01 = y.x, r02 = z.x;
    float r10 = x.y, r11 = y.y, r12 = z.y;
    float r20 = x.z, r21 = y.z, r22 = z.z;
    float trace = r00 + r11 + r22;
    float4 q;
    if (trace > 0.0f)
    {
        float s = sqrt(trace + 1.0f) * 2.0f;
        q = float4((r21 - r12) / s, (r02 - r20) / s, (r10 - r01) / s, 0.25f * s);
    }
    else if (r00 > r11 && r00 > r22)
    {
        float s = sqrt(1.0f + r00 - r11 - r22) * 2.0f;
        q = float4(0.25f * s, (r01 + r10) / s, (r02 + r20) / s, (r21 - r12) / s);
    }
    else if (r11 > r22)
    {
        float s = sqrt(1.0f + r11 - r00 - r22) * 2.0f;
        q = float4((r01 + r10) / s, 0.25f * s, (r12 + r21) / s, (r02 - r20) / s);
    }
    else
    {
        float s = sqrt(1.0f + r22 - r00 - r11) * 2.0f;
        q = float4((r02 + r20) / s, (r12 + r21) / s, 0.25f * s, (r10 - r01) / s);
    }
    return normalize(q);
}

// 値の4つの形（EffectValue と同じ意味）
struct Value
{
    float4 a;
    float4 b;
    float4 c;
    float4 d;
    uint kind;          // 0 固定 / 1 範囲 / 2 始め→終わり / 3 曲線
    uint ease;          // 0 直線 / 1 in / 2 out / 3 inOut
    uint salt;
    uint curve;         // 曲線の表の中の始まり（ノードの curveBase に足す）
    uint fromRandom;
    uint toRandom;
    uint perComponent;  // 範囲を成分ごとに別の乱数で（ベクトル。色は2色の間を1つの割合で）
    uint pad;
};

static const uint kCurveSamples = 33; // 曲線の表の点の数

static const uint kShapePoint = 0u;
static const uint kShapeSphere = 1u;
static const uint kShapeCircle = 2u;
static const uint kShapeBox = 3u;
static const uint kShapeModel = 4u;

static const uint kFloorNone = 0u;
static const uint kFloorBounce = 1u;
static const uint kFloorKill = 2u;

static const uint kParamAlignVelocity = 2u;
static const uint kParamBlendNormal = 4u;  // 半透明（奥から並べる）
static const uint kParamHidden = 8u;       // エディタの目のアイコン

// ノード1つぶんの値
struct NodeParams
{
    Value lifeFrames;
    Value speed;
    Value velocity;
    Value size;
    Value rotation;
    Value color;
    Value intensity;
    Value dissolve;

    float3 shapeOffset;
    uint shapeType;
    float3 shapeDirection;
    float shapeRadius;
    float3 shapeBox;
    float shapeSpreadCos;   // 円すいの開きの cos（1 で広がらない）
    uint shapeSurface;
    uint shapeRadial;
    uint pointOffset;       // モデルの表面の点の表の始まり
    uint pointCount;

    float3 gravity;
    float drag;
    float3 windVelocity;
    float windStrength;
    float3 vortexAxis;
    float vortexStrength;
    float3 vortexCenter;
    float vortexPull;
    float curlStrength;
    float curlScale;
    float curlSpeed;
    uint floorMode;
    float floorHeight;
    float floorBounce;
    float floorFriction;
    uint clock;             // 時間の流れ（0 game / 1 ignoreHitStop / 2 unscaled）

    uint flags;
    float stretchSeconds;
    uint curveBase;
    float pad;
};

// 乱数（EffectAsset.cpp の EffectRandom01 と同じ。同じ種なら CPU と同じ値）
float Random01(uint seed, uint salt)
{
    uint state = seed * 747796405u + salt * 2891336453u + 1u;
    state = state * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return float(((word >> 22u) ^ word) & 0x00FFFFFFu) / 16777216.0f;
}

float EaseValue(uint ease, float t)
{
    t = saturate(t);
    if (ease == 1u) { return t * t; }
    if (ease == 2u) { return 1.0f - (1.0f - t) * (1.0f - t); }
    if (ease == 3u) { return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t); }
    return t;
}

float4 RandomBetween(float4 a, float4 b, uint seed, uint salt, uint perComponent)
{
    if (perComponent != 0u)
    {
        return float4(
            lerp(a.x, b.x, Random01(seed, salt)),
            lerp(a.y, b.y, Random01(seed, salt + 1u)),
            lerp(a.z, b.z, Random01(seed, salt + 2u)),
            a.w);
    }
    return lerp(a, b, Random01(seed, salt));
}

// EffectValue::Evaluate と同じ。曲線は表から読む
float4 EvaluateValue(Value v, float t, uint seed, uint curveBase, StructuredBuffer<float4> curves)
{
    if (v.kind == 0u) { return v.a; }
    if (v.kind == 1u) { return RandomBetween(v.a, v.b, seed, v.salt, v.perComponent); }
    if (v.kind == 2u)
    {
        float4 from = v.fromRandom != 0u ? RandomBetween(v.a, v.b, seed, v.salt, v.perComponent) : v.a;
        float4 to = v.toRandom != 0u ? RandomBetween(v.c, v.d, seed, v.salt + 4u, v.perComponent) : v.c;
        return lerp(from, to, EaseValue(v.ease, t));
    }
    float x = saturate(t) * float(kCurveSamples - 1u);
    uint i = min(uint(x), kCurveSamples - 2u);
    uint base = curveBase + v.curve;
    return lerp(curves[base + i], curves[base + i + 1u], x - float(i));
}

float ToLinear(float c)
{
    return c <= 0.04045f ? c / 12.92f : pow((c + 0.055f) / 1.055f, 2.4f);
}

// counters の場所（RWByteAddressBuffer）
static const uint kCounterDead = 0u;
static const uint kCounterAlive = 4u;
static const uint kCounterAliveNext = 8u;
static const uint kCounterAdd = 12u;
static const uint kCounterNormal = 16u;
static const uint kCounterDropped = 20u;

// args の場所（dispatch は 3 つの数、draw は 4 つの数）
static const uint kArgsPass = 0u;     // 生きている粒を回す（Simulate・Cull）
static const uint kArgsScatter = 12u;
static const uint kArgsDrawAdd = 24u;
static const uint kArgsDrawNormal = 40u;

// 半透明の並べ替えの箱の数（距離を対数で割る。100 m 先で 5 cm くらいの細かさ）
static const uint kSortBuckets = 16384u;
static const float kSortFarDistance = 2000.0f;

// 1回の計算の定数（EffectGpuParticles.cpp の StepConstants）
struct StepConstants
{
    float4x4 viewProjection;
    float3 cameraPosition;
    uint maxParticles;
    float4 seconds;   // 時間の流れごとの、この回に進める秒
    float4 times;     // 時間の流れごとの、始めからの秒（カールノイズの流れ）
    uint emitTotal;   // この回に出す粒の数
    uint recordCount;
    float2 pad;
};
ConstantBuffer<StepConstants> gStep : register(b0);

struct PassMode
{
    uint mode;
};
ConstantBuffer<PassMode> gPass : register(b1);

// どのコンピュートシェーダも同じルートの並び。使う物だけ宣言する（ルートは EffectGpuParticles.cpp）
