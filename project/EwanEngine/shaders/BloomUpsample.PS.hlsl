#include "Fullscreen.hlsli"

// ブルームの拡大。1つ小さい段を 3x3 のテント（中ほど重い）でぼかしながら拡大し、この段に足す（足すのはブレンドの add）。
// 小さいほうから順に足し戻すので、最後のいちばん大きい段に全部の段のにじみが重なる。

Texture2D<float4> gSource : register(t0);
SamplerState gSampler : register(s0);

struct UpsampleParams
{
    float2 texelSize; // 読む（小さいほうの）絵の1画素の大きさ（UV）
    float radius;
    float pad;
};
ConstantBuffer<UpsampleParams> gParams : register(b0);

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    const float2 uv = input.texcoord;
    const float2 o = gParams.texelSize * gParams.radius;
    float3 color = gSource.SampleLevel(gSampler, uv, 0.0f).rgb * 4.0f;
    color += gSource.SampleLevel(gSampler, uv + float2(-o.x, 0.0f), 0.0f).rgb * 2.0f;
    color += gSource.SampleLevel(gSampler, uv + float2(o.x, 0.0f), 0.0f).rgb * 2.0f;
    color += gSource.SampleLevel(gSampler, uv + float2(0.0f, -o.y), 0.0f).rgb * 2.0f;
    color += gSource.SampleLevel(gSampler, uv + float2(0.0f, o.y), 0.0f).rgb * 2.0f;
    color += gSource.SampleLevel(gSampler, uv + float2(-o.x, -o.y), 0.0f).rgb;
    color += gSource.SampleLevel(gSampler, uv + float2(o.x, -o.y), 0.0f).rgb;
    color += gSource.SampleLevel(gSampler, uv + float2(-o.x, o.y), 0.0f).rgb;
    color += gSource.SampleLevel(gSampler, uv + float2(o.x, o.y), 0.0f).rgb;
    // 足すブレンドは src × alpha + dst なので、alpha は 1
    return float4(color / 16.0f, 1.0f);
}
