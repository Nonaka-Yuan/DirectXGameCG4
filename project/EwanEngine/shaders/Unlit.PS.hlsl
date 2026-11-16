#include "Lighting.hlsli"

// 光を受けない。色（材質の色 × テクスチャ）と自分で光る色をそのまま出す（看板・光る物・UI っぽい物）。
// 光・影・環境光は読まない（ルートパラメータの並びは Pbr とそろえてあるので、使わない物も RenderSystem は設定する）。

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    const float2 uv = input.texcoord;
    const float4 baseSample = gBaseColorTexture.Sample(gSampler, uv);
    const float4 baseColor = gMaterial.baseColor * float4(SrgbToLinear(baseSample.rgb), baseSample.a);
    const float3 color = ApplyFog(baseColor.rgb + Emissive(uv),input.worldPosition,input.cameraPos);
    return float4(color, baseColor.a);
}
