#include "Fullscreen.hlsli"

// CopyImage を基にした、輝度によるグラデーション（グレースケール）。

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

    // 人の目は同じ強さでRGBが光っていても緑を最も明るく感じる。
    // そこでBT.709の重み（R=0.2125 / G=0.7154 / B=0.0721）を掛けて足し合わせ、輝度を求める。
    // 「変換＝行列（内積）の積」なので、単純平均ではなく dot で書く
    float value = dot(output.color.rgb, float3(0.2125f, 0.7154f, 0.0721f));
    output.color.rgb = float3(value, value, value);

    return output;
}
