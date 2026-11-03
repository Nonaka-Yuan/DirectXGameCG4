#include "EffectCommon.hlsli"

Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

// 溶けて消える模様（値のノイズを4段重ねた物）。絵を持たなくても溶けるように、形の中の位置から作る
float Hash(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

float ValueNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0f - 2.0f * f);
    float a = Hash(i);
    float b = Hash(i + float2(1.0f, 0.0f));
    float c = Hash(i + float2(0.0f, 1.0f));
    float d = Hash(i + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float DissolveNoise(float2 p)
{
    float sum = 0.0f;
    float amplitude = 0.5f;
    for (int k = 0; k < 4; ++k)
    {
        sum += ValueNoise(p) * amplitude;
        p *= 2.03f;
        amplitude *= 0.5f;
    }
    return sum / 0.9375f;
}

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    float4 color = input.color;

    // 絵の色は sRGB。光の足し算は線形でするので直す（絵が無いときは白が来る）
    float4 t = gTexture.Sample(gSampler, input.uv);
    color.rgb *= pow(t.rgb, 2.2f);
    color.a *= t.a;

    // 絵が無いときのやわらかい形
    if (input.flags & kFlagSoftCircle)
    {
        float d = saturate(1.0f - length(input.shapeUV * 2.0f - 1.0f));
        color.a *= d * d;
    }
    if (input.flags & kFlagSoftBand)
    {
        float band = sin(saturate(input.shapeUV.y) * 3.14159265f);
        color.a *= band * band;
    }

    // 縁だけ光る（面がカメラに対して横を向く所ほど明るい）
    if (input.dissolve.z > 0.0f && (input.flags & kFlagHasNormal))
    {
        float3 n = normalize(input.worldNormal);
        float3 v = normalize(gCamera.position - input.worldPosition);
        float rim = pow(1.0f - saturate(abs(dot(n, v))), input.dissolve.z);
        color.rgb *= 1.0f + rim * input.dissolve.w;
        if (input.flags & kFlagRimAlpha)
        {
            color.a *= rim;
        }
    }

    // 溶けて消える。模様が割合より小さい所を捨て、そのすぐ上の幅を縁の色にする
    if (input.dissolve.x > 0.0f)
    {
        float n = DissolveNoise(input.shapeUV * 6.0f);
        if (n < input.dissolve.x)
        {
            discard;
        }
        if (n < input.dissolve.x + input.dissolve.y)
        {
            color.rgb = input.edgeColor;
        }
    }

    if (color.a <= 0.0f)
    {
        discard;
    }
    return color;
}
