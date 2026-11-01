#include "Fullscreen.hlsli"

// ブルームの縮小。読む絵の 13 点を重みを付けて混ぜ、半分の大きさにする（Jimenez「Next Generation Post Processing in Call of Duty」）。
// 4点の単純な平均より、縮めたときのちらつき（明るい点が段ごとに出たり消えたりする）が少ない。
// 最初の段だけ、明るい所を取り出す（prefilter）。境目は knee の幅でなめらかにする（急に切るとにじみの縁が見える）。

Texture2D<float4> gSource : register(t0);
SamplerState gSampler : register(s0);

struct BloomParams
{
    float2 texelSize; // 読む絵の1画素の大きさ（UV）
    float threshold;
    float knee;
    int prefilter;
    float3 pad;
};
ConstantBuffer<BloomParams> gParams : register(b0);

float3 Fetch(float2 uv, float2 offset)
{
    return gSource.SampleLevel(gSampler, uv + offset * gParams.texelSize, 0.0f).rgb;
}

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    const float2 uv = input.texcoord;
    const float3 a = Fetch(uv, float2(-2, -2));
    const float3 b = Fetch(uv, float2(0, -2));
    const float3 c = Fetch(uv, float2(2, -2));
    const float3 d = Fetch(uv, float2(-2, 0));
    const float3 e = Fetch(uv, float2(0, 0));
    const float3 f = Fetch(uv, float2(2, 0));
    const float3 g = Fetch(uv, float2(-2, 2));
    const float3 h = Fetch(uv, float2(0, 2));
    const float3 i = Fetch(uv, float2(2, 2));
    const float3 j = Fetch(uv, float2(-1, -1));
    const float3 k = Fetch(uv, float2(1, -1));
    const float3 l = Fetch(uv, float2(-1, 1));
    const float3 m = Fetch(uv, float2(1, 1));
    float3 color = e * 0.125f + (a + c + g + i) * 0.03125f + (b + d + f + h) * 0.0625f + (j + k + l + m) * 0.125f;

    if (gParams.prefilter != 0)
    {
        // とても明るい1点（太陽の円盤など）が画面じゅうに広がらないよう、先に上限を掛ける
        color = min(color, 64.0f);
        const float brightness = max(color.r, max(color.g, color.b));
        float soft = clamp(brightness - gParams.threshold + gParams.knee, 0.0f, 2.0f * gParams.knee);
        soft = soft * soft / (4.0f * gParams.knee + 1e-5f);
        color *= max(soft, brightness - gParams.threshold) / max(brightness, 1e-5f);
    }
    return float4(color, 1.0f);
}
