#include "EffectCommon.hlsli"

// EffectSystem.cpp の MeshGpu と同じ並び（Model と共有）。**片方を変えたらもう片方も**
struct MeshInstance
{
    float4x4 world;
    float innerRadius;
    float outerRadius;
    float arc;       // 開き（ラジアン）
    float pad;
    Surface surface;
};
StructuredBuffer<MeshInstance> gInstances : register(t0);

// 輪をいくつに切るか。EffectSystem.cpp の kRingSegments と同じ（1つの切れ目 = 三角形2枚 = 6頂点）
static const uint kSegments = 48;

// 切れ目1つの6頂点: (切れ目の中の位置 0/1, 内 0 / 外 1)
static const float2 kCorners[6] =
{
    float2(0.0f, 0.0f), float2(1.0f, 0.0f), float2(0.0f, 1.0f),
    float2(0.0f, 1.0f), float2(1.0f, 0.0f), float2(1.0f, 1.0f),
};

VertexShaderOutput main(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID)
{
    MeshInstance m = gInstances[instanceId];
    uint segment = vertexId / 6;
    float2 corner = kCorners[vertexId % 6];

    // 寝た輪（ローカルの XZ）。u は周の割合、v は内 → 外
    float u = (segment + corner.x) / kSegments;
    float angle = m.arc * u;
    float radius = lerp(m.innerRadius, m.outerRadius, corner.y);
    float3 local = float3(cos(angle) * radius, 0.0f, sin(angle) * radius);
    float3 world = mul(float4(local, 1.0f), m.world).xyz;

    VertexShaderOutput output;
    output.position = mul(float4(world, 1.0f), gCamera.viewProjection);
    output.worldPosition = world;
    output.worldNormal = normalize(mul(float3(0.0f, 1.0f, 0.0f), (float3x3)m.world));
    FillSurface(output, m.surface, float2(u, corner.y));
    return output;
}
