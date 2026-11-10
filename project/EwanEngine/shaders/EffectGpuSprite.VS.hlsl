#include "EffectCommon.hlsli"

// GPU で動かす粒の板。粒の値を読むだけ（動かすのはコンピュートシェーダ）。
// EffectParticle.hlsli は CS の定数も宣言するので、ここでは粒とノードの並びだけを同じ物として持つ

struct Particle
{
    float3 position;
    float age;
    float3 direction;
    float life;
    float3 force;
    uint seed;
    float3 worldVelocity;
    uint slot;
    float3 origin;
    float size;
    float4 color;
    float rotation;
    float dissolve;
    float2 pad;
    float4 frameRotation; // EffectParticle.hlsli と同じ並び（ここでは使わないが、大きさをそろえる）
};

// ノードの見た目の項目（ECS/Effects/EffectGpuParticles.cpp の DrawParamsGpu と同じ並び）
struct DrawParams
{
    uint textureIndex;
    uint flags;
    float stretchSeconds;
    uint pad0;
    float2 uvScroll;
    uint flipColumns;
    uint flipRows;
    uint flipCount;
    uint flipOverLife;
    float flipFps;
    float edgeWidth;
    float3 edgeColor;
    float pad1;
};

static const uint kParamSoftCircle = 1u;
static const uint kParamAlignVelocity = 2u;

StructuredBuffer<Particle> gParticles : register(t0);
StructuredBuffer<uint> gDrawList : register(t1);
StructuredBuffer<DrawParams> gParams : register(t2);

static const float2 kCorners[6] =
{
    float2(-0.5f, 0.5f), float2(0.5f, 0.5f), float2(-0.5f, -0.5f),
    float2(-0.5f, -0.5f), float2(0.5f, 0.5f), float2(0.5f, -0.5f),
};

VertexShaderOutput main(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID)
{
    Particle p = gParticles[gDrawList[instanceId]];
    DrawParams node = gParams[p.slot];
    float2 corner = kCorners[vertexId];

    float3 right;
    float3 up;
    float2 size = float2(p.size, p.size);
    float speed = length(p.worldVelocity);
    if ((node.flags & kParamAlignVelocity) != 0u && speed > 1e-4f)
    {
        // 動く向きを縦にして、横はカメラから見て直角に（線の火花）
        up = p.worldVelocity / speed;
        size.y += speed * node.stretchSeconds;
        float3 toCamera = normalize(gCamera.position - p.position);
        right = cross(toCamera, up);
        float len = length(right);
        right = len > 1e-4f ? right / len : gCamera.right;
    }
    else
    {
        float c = cos(p.rotation);
        float sn = sin(p.rotation);
        right = gCamera.right * c + gCamera.up * sn;
        up = -gCamera.right * sn + gCamera.up * c;
    }

    float3 world = p.position + right * (corner.x * size.x) + up * (corner.y * size.y);

    // パラパラ漫画と絵の流れ（EffectDrawer.cpp の MakeSurface と同じ）
    float seconds = p.age / 60.0f;
    float4 uvRect = float4(0.0f, 0.0f, 1.0f, 1.0f);
    if (node.flipColumns > 1u || node.flipRows > 1u)
    {
        uint count = node.flipCount > 0u ? node.flipCount : node.flipColumns * node.flipRows;
        uint frame = node.flipOverLife != 0u
            ? min(uint(saturate(p.age / p.life) * float(count)), count - 1u)
            : uint(seconds * node.flipFps) % count;
        float w = 1.0f / float(node.flipColumns);
        float h = 1.0f / float(node.flipRows);
        uvRect = float4(float(frame % node.flipColumns) * w, float(frame / node.flipColumns) * h, w, h);
    }
    uvRect.xy += frac(node.uvScroll * seconds);

    Surface surface = (Surface)0;
    surface.color = p.color;
    surface.uvRect = uvRect;
    surface.dissolve = p.dissolve;
    surface.edgeWidth = node.edgeWidth;
    surface.flags = (node.flags & kParamSoftCircle) != 0u ? kFlagSoftCircle : 0u;
    surface.edge = float4(node.edgeColor, 0.0f);

    VertexShaderOutput output;
    output.position = mul(float4(world, 1.0f), gCamera.viewProjection);
    output.worldPosition = world;
    output.worldNormal = normalize(gCamera.position - p.position);
    FillSurface(output, surface, float2(corner.x + 0.5f, 0.5f - corner.y));
    output.textureIndex = node.textureIndex;
    return output;
}
