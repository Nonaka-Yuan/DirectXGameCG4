#include "Fullscreen.hlsli"

// HDR のゲームの絵を、画面の絵（0〜1）にする。ここが明るさを丸める唯一の場所。
// 画面の効果もこの1パスで掛ける（どれも「その画素と近くの数点」で決まるので、パスを増やさない）。順番に意味がある:
//   1. 読む: ラジアルブラー（中心へ向かって数点）× 色収差（赤と青をずらして読む）。ブルームも同じ所で読む
//   2. 露出を掛ける
//   3. 色の調整（色温度・色味・フィルタ → コントラスト → 彩度）。光の量のまま（線形の HDR）で掛ける
//   4. トーンマップ（1 を超える明るさを 0〜1 へなめらかに押し込む）
//   5. ビネット・フラッシュ（0〜1 になった絵に重ねる。フラッシュの白はちゃんと白になる）
//   6. 線形の明るさを画面の sRGB に直す（光の計算を線形でしている絵だけ）
//   7. 粒（人の目に等間隔な sRGB で足す。暗い所ほど目立つ）
// 効果は全部、強さ 0 で何もしない。tonemap = 0（丸めない）で sRGB にも直さないと、旧 API のゲームの今までの見た目になる。

Texture2D<float4> gScene : register(t0);
Texture2D<float4> gBloom : register(t1);
SamplerState gSampler : register(s0);

// HdrPostProcess.cpp の TonemapParams と同じ並び（144 バイト）
struct TonemapParams
{
    float exposure;
    float bloomIntensity;
    int tonemap; // 0 = なし、1 = ACES、2 = Reinhard
    int flags;   // 1 = sRGB に直す、2 = 白黒
    float4 grading0; // 色温度・色味・フィルタをまとめた 3x3（行ごと）
    float4 grading1;
    float4 grading2;
    float contrast;
    float saturation;
    float chromaticAberration;
    float radialBlur;
    float2 radialCenter;
    float aspect;
    float grainIntensity;
    float3 vignetteColor;
    float vignetteIntensity;
    float vignetteSmoothness;
    float grainSize;
    float grainSeed;
    float flashIntensity;
    float3 flashColor;
    float pad;
};
ConstantBuffer<TonemapParams> gParams : register(b0);

static const float3 kLuma = float3(0.2126f, 0.7152f, 0.0722f);
// ラジアルブラーで読む点の数
static const int kRadialSamples = 16;
// 色収差の強さ 1 で、画面の中心から端までの距離に掛ける割合
static const float kChromaticScale = 0.03f;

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
    const float luminance = dot(color, kLuma);
    return saturate(color / (1.0f + luminance));
}

float3 LinearToSrgb(float3 c)
{
    c = saturate(c);
    return select(c <= 0.0031308f, c * 12.92f, 1.055f * pow(c, 1.0f / 2.4f) - 0.055f);
}

// ゲームの絵とブルームを uv で読む。色収差があれば、赤は外へ・青は内へずらして読む
float3 SampleScene(float2 uv, float2 shift)
{
    float3 color;
    if (gParams.chromaticAberration > 0.0f)
    {
        color.r = gScene.SampleLevel(gSampler, uv + shift, 0.0f).r;
        color.g = gScene.SampleLevel(gSampler, uv, 0.0f).g;
        color.b = gScene.SampleLevel(gSampler, uv - shift, 0.0f).b;
    }
    else
    {
        color = gScene.SampleLevel(gSampler, uv, 0.0f).rgb;
    }
    return color + gBloom.SampleLevel(gSampler, uv, 0.0f).rgb * gParams.bloomIntensity;
}

// 画素ごとに決まる 0〜1 の乱れた値（粒の模様）
float Hash(float2 p)
{
    const float3 p3 = frac(float3(p.xyx) * 0.1031f);
    const float3 q = p3 + dot(p3, p3.yzx + 33.33f);
    return frac((q.x + q.y) * q.z);
}

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    const float2 uv = input.texcoord;

    // --- 1. 読む（ラジアルブラー × 色収差） ---
    // 色収差: 画面の中心からの向きに、端ほど大きくずらす
    const float2 shift = (uv - 0.5f) * gParams.chromaticAberration * kChromaticScale;
    float3 color;
    if (gParams.radialBlur > 0.0f)
    {
        // 中心へ向かって、中心までの距離 × radialBlur の長さを等間隔に読んで平均する（中心は動かない）
        const float2 toCenter = (gParams.radialCenter - uv) * gParams.radialBlur;
        // 読む位置を画素ごとに少しずらす（点の数が少ないと、ずれた複製が段になって見えるので、細かい粒に変える）
        const float jitter = Hash(input.position.xy);
        color = 0.0f;
        [loop]
        for (int i = 0; i < kRadialSamples; ++i)
        {
            const float t = ((float)i + jitter) / (float)kRadialSamples;
            color += SampleScene(uv + toCenter * t, shift);
        }
        color /= (float)kRadialSamples;
    }
    else
    {
        color = SampleScene(uv, shift);
    }

    // --- 2. 露出 ---
    color *= gParams.exposure;

    // --- 3. 色の調整（線形の HDR） ---
    color = max(float3(dot(gParams.grading0.xyz, color), dot(gParams.grading1.xyz, color), dot(gParams.grading2.xyz, color)), 0.0f);
    if (gParams.contrast != 1.0f)
    {
        // 中間の灰（0.18）を中心に、明るさの比（対数）で広げる。HDR の明るい所も壊れない
        color = 0.18f * pow(color / 0.18f + 1e-6f, gParams.contrast);
    }
    const float luminance = dot(color, kLuma);
    color = max(lerp(luminance.xxx, color, gParams.saturation), 0.0f);

    // --- 4. トーンマップ ---
    if (gParams.tonemap == 1) { color = Aces(color); }
    else if (gParams.tonemap == 2) { color = Reinhard(color); }
    else { color = saturate(color); }

    // --- 5. ビネット・フラッシュ ---
    if (gParams.vignetteIntensity > 0.0f)
    {
        // 中心 0・四隅 1 の距離（横長でも丸く暗くなるように、横は縦横比を掛ける）
        const float2 d = (uv - 0.5f) * float2(gParams.aspect, 1.0f);
        const float dist = length(d) / length(float2(gParams.aspect, 1.0f) * 0.5f);
        const float edge = smoothstep(1.0f - gParams.vignetteSmoothness, 1.0f, dist);
        color = lerp(color, gParams.vignetteColor, edge * gParams.vignetteIntensity);
    }
    color = lerp(color, gParams.flashColor, gParams.flashIntensity);

    // --- 6. sRGB ---
    if ((gParams.flags & 1) != 0) { color = LinearToSrgb(color); }

    // --- 7. 粒 ---
    if (gParams.grainIntensity > 0.0f)
    {
        const float2 cell = floor(input.position.xy / gParams.grainSize);
        const float noise = Hash(cell + gParams.grainSeed * 17.0f) - 0.5f;
        // 明るい所では目立ちにくくする（フィルムと同じ）
        const float response = 1.0f - 0.6f * dot(color, kLuma);
        color = saturate(color + noise * gParams.grainIntensity * 0.25f * response);
    }

    if ((gParams.flags & 2) != 0) { color = dot(color, float3(0.2125f, 0.7154f, 0.0721f)); }
    return float4(color, 1.0f);
}
