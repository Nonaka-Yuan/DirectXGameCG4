#include "EffectCommon.hlsli"

// EffectSystem.cpp の MeshGpu と同じ並び（Ring と共有）。**片方を変えたらもう片方も**
struct MeshInstance
{
    float4x4 world;
    float innerRadius;
    float outerRadius;
    float arc;
    float pad;
    Surface surface;
};
StructuredBuffer<MeshInstance> gInstances : register(t0);

struct VertexShaderInput
{
    float4 position : POSITION0;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
};

VertexShaderOutput main(VertexShaderInput input, uint instanceId : SV_InstanceID)
{
    MeshInstance m = gInstances[instanceId];
    float3 world = mul(float4(input.position.xyz, 1.0f), m.world).xyz;

    VertexShaderOutput output;
    output.position = mul(float4(world, 1.0f), gCamera.viewProjection);
    output.worldPosition = world;
    output.worldNormal = normalize(mul(input.normal, (float3x3)m.world));
    FillSurface(output, m.surface, input.texcoord);
    return output;
}
