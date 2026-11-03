#include "EffectCommon.hlsli"

// EffectSystem.cpp の RibbonVertexGpu と同じ並び。帯の頂点は CPU が作る（粒を古い順につないだ2列）。**片方を変えたらもう片方も**
struct RibbonVertex
{
    float3 position;
    float pad0;
    float2 shapeUV;  // u: 帯の長さの割合（新しい 0 → 古い 1）、v: 幅（0 / 1）
    float2 pad1;
    Surface surface;
};
StructuredBuffer<RibbonVertex> gVertices : register(t0);

// 三角形の帯（TRIANGLESTRIP）で描く。頂点は 2 × 粒の数
VertexShaderOutput main(uint vertexId : SV_VertexID)
{
    RibbonVertex v = gVertices[vertexId];

    VertexShaderOutput output;
    output.position = mul(float4(v.position, 1.0f), gCamera.viewProjection);
    output.worldPosition = v.position;
    output.worldNormal = normalize(gCamera.position - v.position);
    FillSurface(output, v.surface, v.shapeUV);
    return output;
}
