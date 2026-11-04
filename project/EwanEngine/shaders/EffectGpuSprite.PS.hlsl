#include "EffectCommon.hlsli"
#include "EffectSurfaceShade.hlsli"

// GPU で動かす粒の色。1回の描画に色々な絵の粒が混ざるので（奥から並べるため）、絵は SRV のヒープの番号で引く
Texture2D<float4> gTextures[1024] : register(t0);
SamplerState gSampler : register(s0);

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    return ShadeSurface(input, gTextures[NonUniformResourceIndex(input.textureIndex)].Sample(gSampler, input.uv));
}
