#include "Fullscreen.hlsli"

// RenderTextureの中身をそのまま書き出すだけのPixelShader。
// ポストエフェクトを切っているときの経路であり、
// 「効果を足したのに絵が変わった」を切り分けるための基準でもある。

Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;
    output.color = gTexture.Sample(gSampler, input.texcoord);

    return output;
}
