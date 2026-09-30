#include "Particle2D.hlsli"

struct Material
{
    float4 color;
    float4x4 uvTransform;
};

Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

ConstantBuffer<Material> gMaterial : register(b0);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;
    
    // UVトランスフォームの適用
    float4 transformedUV = mul(float4(input.texcoord, 0.0f, 1.0f), gMaterial.uvTransform);
    float4 textureColor = gTexture.Sample(gSampler, transformedUV.xy);
    
    float luminance = dot(textureColor.rgb, float3(0.299f, 0.587f, 0.114f));
    
    textureColor.a = min(textureColor.a, luminance);
    output.color = gMaterial.color * textureColor * input.color;
    
    if(output.color.a == 0.0f)
    {
        discard;
    }
    
    return output;
}