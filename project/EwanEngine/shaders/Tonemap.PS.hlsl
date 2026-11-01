#include "Fullscreen.hlsli"

// HDR のゲームの絵を、画面の絵（0〜1）にする。ここが明るさを丸める唯一の場所。
//   1. ブルームを足し、露出を掛ける
//   2. トーンマップ（1 を超える明るさを 0〜1 へなめらかに押し込む）
//   3. 線形の明るさを画面の sRGB に直す（光の計算を線形でしている絵だけ）
// tonemap = 0（丸めない）で sRGB にも直さないと、旧 API のゲームの今までの見た目（1 を超えた所を切るだけ）になる。

Texture2D<float4> gScene : register(t0);
Texture2D<float4> gBloom : register(t1);
SamplerState gSampler : register(s0);

struct TonemapParams
{
    float exposure;
    float bloomIntensity;
    int tonemap; // 0 = なし、1 = ACES、2 = Reinhard
    int flags;   // 1 = sRGB に直す、2 = 白黒
};
ConstantBuffer<TonemapParams> gParams : register(b0);

// ACES（映画の色の決まり）を近い式にしたもの（Stephen Hill の fit）。暗い所はほぼそのまま、明るい所は白へなめらかに寄る
static const float3x3 kAcesInput =
{
    0.59719f, 0.35458f, 0.04823f,
    0.07600f, 0.90834f, 0.01566f,
    0.02840f, 0.13383f, 0.83777f
};
static const float3x3 kAcesOutput =
{
    1.60475f, -0.53108f, -0.07367f,
    -0.10208f, 1.10813f, -0.00605f,
    -0.00327f, -0.07276f, 1.07602f
};

float3 RrtAndOdtFit(float3 v)
{
    const float3 a = v * (v + 0.0245786f) - 0.000090537f;
    const float3 b = v * (0.983729f * v + 0.4329510f) + 0.238081f;
    return a / b;
}

float3 Aces(float3 color)
{
    color = mul(kAcesInput, color);
    color = RrtAndOdtFit(color);
    return saturate(mul(kAcesOutput, color));
}

float3 Reinhard(float3 color)
{
    // 明るさ（輝度）だけを丸めて、色合いは保つ
    const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    return saturate(color / (1.0f + luminance));
}

float3 LinearToSrgb(float3 c)
{
    c = saturate(c);
    return select(c <= 0.0031308f, c * 12.92f, 1.055f * pow(c, 1.0f / 2.4f) - 0.055f);
}

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    float3 color = gScene.SampleLevel(gSampler, input.texcoord, 0.0f).rgb;
    color += gBloom.SampleLevel(gSampler, input.texcoord, 0.0f).rgb * gParams.bloomIntensity;
    color *= gParams.exposure;

    if (gParams.tonemap == 1) { color = Aces(color); }
    else if (gParams.tonemap == 2) { color = Reinhard(color); }
    else { color = saturate(color); }

    if ((gParams.flags & 1) != 0) { color = LinearToSrgb(color); }
    if ((gParams.flags & 2) != 0) { color = dot(color, float3(0.2125f, 0.7154f, 0.0721f)); }
    return float4(color, 1.0f);
}
