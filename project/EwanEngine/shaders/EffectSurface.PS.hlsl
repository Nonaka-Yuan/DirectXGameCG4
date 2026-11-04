#include "EffectCommon.hlsli"
#include "EffectSurfaceShade.hlsli"

Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    return ShadeSurface(input, gTexture.Sample(gSampler, input.uv));
}
