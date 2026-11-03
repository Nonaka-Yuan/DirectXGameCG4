#include "Fullscreen.hlsli"

// エフェクトエディタのプレビューの背景と床のグリッド（EffectPreview）。
// 画面の点ごとにカメラから光線を飛ばし、y = 0 の床に当たればグリッドを描いて、その深さを書く（エフェクトが床に隠れるように）。
// 当たらなければ背景の色で、深さはいちばん奥。

// EffectPreview.cpp の GridParams と同じ並び。**片方を変えたらもう片方も**
struct GridParams
{
    float4x4 inverseViewProjection;
    float4x4 viewProjection;
    float3 cameraPosition;
    float showGrid;    // 0 なら床を描かない（背景だけ）
    float3 background; // 線形の色
    float pad;
};
ConstantBuffer<GridParams> gParams : register(b0);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
    float depth : SV_DEPTH;
};

PixelShaderOutput main(VertexShaderOutput input)
{
    // 画面の位置 → 近い面と遠い面のワールドの点
    float2 ndc = float2(input.texcoord.x * 2.0f - 1.0f, 1.0f - input.texcoord.y * 2.0f);
    float4 nearPoint = mul(float4(ndc, 0.0f, 1.0f), gParams.inverseViewProjection);
    float4 farPoint = mul(float4(ndc, 1.0f, 1.0f), gParams.inverseViewProjection);
    nearPoint /= nearPoint.w;
    farPoint /= farPoint.w;
    float3 direction = normalize(farPoint.xyz - nearPoint.xyz);

    PixelShaderOutput output;
    output.color = float4(gParams.background, 1.0f);
    output.depth = 1.0f;

    if (gParams.showGrid > 0.0f && direction.y < -1e-4f)
    {
        float t = -nearPoint.y / direction.y;
        float3 p = nearPoint.xyz + direction * t;

        // 1m ごとの線。画素の幅（fwidth）で太さをそろえ、遠くでちらつかないようにする
        float2 c = p.xz;
        float2 w = max(fwidth(c), 1e-4f);
        float2 g = abs(frac(c - 0.5f) - 0.5f) / w;
        float gridLine = 1.0f - saturate(min(g.x, g.y));
        float axisX = 1.0f - saturate(abs(p.z) / w.y); // X 軸（赤）
        float axisZ = 1.0f - saturate(abs(p.x) / w.x); // Z 軸（青）
        float fade = saturate(1.0f - length(p.xz - gParams.cameraPosition.xz) / 40.0f);

        float3 color = gParams.background * 1.5f + 0.01f;
        color = lerp(color, float3(0.18f, 0.18f, 0.2f), gridLine * fade);
        color = lerp(color, float3(0.5f, 0.08f, 0.08f), axisX * fade);
        color = lerp(color, float3(0.08f, 0.15f, 0.5f), axisZ * fade);
        output.color = float4(color, 1.0f);

        float4 clip = mul(float4(p, 1.0f), gParams.viewProjection);
        output.depth = saturate(clip.z / clip.w);
    }
    return output;
}
