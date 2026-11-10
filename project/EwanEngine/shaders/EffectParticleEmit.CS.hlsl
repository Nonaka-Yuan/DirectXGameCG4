#include "EffectParticle.hlsli"

// 粒を出す。CPU の EffectInstance::Spawn と同じ計算（同じ種なら同じ場所・向き・値）

// 出す頼み（EffectGpuParticles.cpp の EmitRecord と同じ並び）
struct EmitRecord
{
    float4 frame0;   // 親の枠（行ベクトルの流儀の行列の行）
    float4 frame1;
    float4 frame2;
    float4 frame3;
    uint slot;
    uint seed;       // 出口の種
    uint firstSpawn; // 出口の中で何番目から
    uint count;
    uint first;      // この回の通し番号の始まり（スレッドの番号から頼みを探す）
    float overshootFrames;
    float2 pad;
};
StructuredBuffer<EmitRecord> gRecords : register(t0);
StructuredBuffer<NodeParams> gParams : register(t1);
StructuredBuffer<float4> gCurves : register(t2);

// モデルの表面の点
struct SurfacePoint
{
    float4 position;
    float4 normal;
};
StructuredBuffer<SurfacePoint> gPoints : register(t3);

RWStructuredBuffer<Particle> gParticles : register(u0);
RWStructuredBuffer<uint> gDead : register(u1);
RWStructuredBuffer<uint> gAlive : register(u2);
RWByteAddressBuffer gCounters : register(u4);

static const uint kSaltShape = 0x40000000u;
static const uint kSaltDirection = 0x40000010u;
static const float kPi = 3.14159265f;

// EffectInstance.cpp の Mix と同じ
uint Mix(uint a, uint b)
{
    uint h = a ^ (b + 0x9E3779B9u + (a << 6) + (a >> 2));
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    return h;
}

float3 SafeNormalize(float3 v, float3 fallback)
{
    float len = length(v);
    return len > 1e-6f ? v / len : fallback;
}

float3 RandomDirection(uint seed, uint salt)
{
    float z = 1.0f - 2.0f * Random01(seed, salt);
    float phi = 2.0f * kPi * Random01(seed, salt + 1u);
    float r = sqrt(max(0.0f, 1.0f - z * z));
    return float3(r * cos(phi), z, r * sin(phi));
}

float3 ConeDirection(float3 axis, float cosMax, uint seed)
{
    if (cosMax >= 1.0f) { return axis; }
    float cosTheta = 1.0f - Random01(seed, kSaltDirection) * (1.0f - cosMax);
    float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
    float phi = 2.0f * kPi * Random01(seed, kSaltDirection + 1u);
    float3 helper = abs(axis.y) < 0.99f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    float3 u = normalize(cross(helper, axis));
    float3 v = cross(axis, u);
    return u * (sinTheta * cos(phi)) + v * (sinTheta * sin(phi)) + axis * cosTheta;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gStep.emitTotal) { return; }

    // スレッドの番号から頼みを探す（頼みは first の小さい順）
    uint low = 0u;
    uint high = gStep.recordCount - 1u;
    while (low < high)
    {
        uint middle = (low + high + 1u) / 2u;
        if (gRecords[middle].first <= id.x) { low = middle; } else { high = middle - 1u; }
    }
    EmitRecord record = gRecords[low];

    // 空きを1つ取る。無ければ出さない（数えておく）
    uint previous;
    gCounters.InterlockedAdd(kCounterDead, 0xFFFFFFFFu, previous);
    if (int(previous) <= 0)
    {
        gCounters.InterlockedAdd(kCounterDead, 1u);
        gCounters.InterlockedAdd(kCounterDropped, 1u);
        return;
    }
    uint index = gDead[previous - 1];

    NodeParams node = gParams[record.slot];
    uint seed = Mix(record.seed, record.firstSpawn + (id.x - record.first));

    // 親の枠のローカルで決める
    float3 shapePoint = float3(0.0f, 0.0f, 0.0f);
    float3 shapeNormal = node.shapeDirection;
    if (node.shapeType == kShapeSphere)
    {
        float u = node.shapeSurface != 0u ? 1.0f : pow(Random01(seed, kSaltShape + 2u), 1.0f / 3.0f);
        shapePoint = RandomDirection(seed, kSaltShape) * (node.shapeRadius * u);
    }
    else if (node.shapeType == kShapeCircle)
    {
        float angle = 2.0f * kPi * Random01(seed, kSaltShape);
        float u = node.shapeSurface != 0u ? 1.0f : sqrt(Random01(seed, kSaltShape + 1u));
        shapePoint = float3(cos(angle) * node.shapeRadius * u, 0.0f, sin(angle) * node.shapeRadius * u);
    }
    else if (node.shapeType == kShapeBox)
    {
        shapePoint = float3(
            (Random01(seed, kSaltShape) - 0.5f) * node.shapeBox.x,
            (Random01(seed, kSaltShape + 1u) - 0.5f) * node.shapeBox.y,
            (Random01(seed, kSaltShape + 2u) - 0.5f) * node.shapeBox.z);
    }
    else if (node.shapeType == kShapeModel && node.pointCount > 0u)
    {
        uint which = min(uint(Random01(seed, kSaltShape) * float(node.pointCount)), node.pointCount - 1u);
        SurfacePoint surfacePoint = gPoints[node.pointOffset + which];
        shapePoint = surfacePoint.position.xyz * node.shapeBox;
        shapeNormal = surfacePoint.normal.xyz;
    }

    float3 local = node.shapeOffset + shapePoint;
    float3 direction = node.shapeDirection;
    if (node.shapeRadial != 0u)
    {
        direction = node.shapeType == kShapeModel ? shapeNormal : SafeNormalize(shapePoint, node.shapeDirection);
    }
    direction = ConeDirection(direction, node.shapeSpreadCos, seed);

    // 親から離れて動くので、出た時にワールドへ写す（行ベクトルの流儀）
    float3 world = local.x * record.frame0.xyz + local.y * record.frame1.xyz + local.z * record.frame2.xyz + record.frame3.xyz;
    float3 worldDirection = direction.x * record.frame0.xyz + direction.y * record.frame1.xyz + direction.z * record.frame2.xyz;

    Particle p = (Particle)0;
    p.seed = seed;
    p.slot = record.slot;
    p.life = max(EvaluateValue(node.lifeFrames, 0.0f, seed, node.curveBase, gCurves).x, 0.001f);
    p.direction = SafeNormalize(worldDirection, direction);
    p.position = world;
    p.origin = record.frame3.xyz;
    p.frameRotation = FrameToQuaternion(record.frame0.xyz, record.frame2.xyz);

    // 刻みの途中で出た粒は、その分だけ進めておく
    p.age = record.overshootFrames;
    float t = saturate(p.age / p.life);
    float speed = EvaluateValue(node.speed, t, seed, node.curveBase, gCurves).x;
    // velocity はエフェクトの向き（親の向きで回す）
    float3 velocity = RotateByQuaternion(p.frameRotation, EvaluateValue(node.velocity, t, seed, node.curveBase, gCurves).xyz);
    p.worldVelocity = p.direction * speed + velocity;
    p.position += p.worldVelocity * (record.overshootFrames / 60.0f);

    // 見た目（描くのは VS が読むだけ）
    float size = EvaluateValue(node.size, t, seed, node.curveBase, gCurves).x;
    float4 color = EvaluateValue(node.color, t, seed, node.curveBase, gCurves);
    float intensity = EvaluateValue(node.intensity, t, seed, node.curveBase, gCurves).x;
    p.size = size;
    p.color = float4(ToLinear(color.r) * intensity, ToLinear(color.g) * intensity, ToLinear(color.b) * intensity, saturate(color.a));
    p.rotation = EvaluateValue(node.rotation, t, seed, node.curveBase, gCurves).x * (kPi / 180.0f);
    p.dissolve = saturate(EvaluateValue(node.dissolve, t, seed, node.curveBase, gCurves).x);

    gParticles[index] = p;

    uint position;
    gCounters.InterlockedAdd(kCounterAlive, 1u, position);
    gAlive[position] = index;
}
