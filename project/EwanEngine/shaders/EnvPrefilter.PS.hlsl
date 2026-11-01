#include "Fullscreen.hlsli"

// 空を焼いた立方体の絵を、ざらつきに合わせてぼかす（映り込み用。PBR の環境光で読む）。
// 段（ミップ）ごとにざらつきを決め、GGX（ハイライトの形）の向きのばらつきどおりに元の絵を読んで平均する。
// 読む向きは「よく出る向きほど多く」選ぶ（重点的サンプリング）。並びは Hammersley（偏りの少ない点の並び）。
// ざらつき 1 の段は、法線の向きで読むと拡散の環境光（空全体の光をならしたもの）の代わりになる。

TextureCube<float4> gSource : register(t0);
SamplerState gSampler : register(s0);

struct PrefilterParams
{
    int face;          // 立方体のどの面か（0..5 = +X -X +Y -Y +Z -Z）
    float roughness;
    int sampleCount;
    float pad;
};
ConstantBuffer<PrefilterParams> gParams : register(b0);

static const float kPi = 3.14159265f;

// 面と UV（-1〜1、v は下向き）から向きを作る。D3D の立方体の絵の決まりどおり
float3 CubeDirection(int face, float2 uv)
{
    const float u = uv.x;
    const float v = uv.y;
    if (face == 0) { return float3(1.0f, -v, -u); }
    if (face == 1) { return float3(-1.0f, -v, u); }
    if (face == 2) { return float3(u, 1.0f, v); }
    if (face == 3) { return float3(u, -1.0f, -v); }
    if (face == 4) { return float3(u, -v, 1.0f); }
    return float3(-u, -v, -1.0f);
}

float2 Hammersley(uint i, uint count)
{
    return float2(float(i) / float(count), float(reversebits(i)) * 2.3283064365386963e-10f);
}

// GGX のばらつきに沿った「なかほどの向き」（法線 n のまわり）
float3 ImportanceSampleGgx(float2 xi, float3 n, float alpha)
{
    const float phi = 2.0f * kPi * xi.x;
    const float cosTheta = sqrt((1.0f - xi.y) / (1.0f + (alpha * alpha - 1.0f) * xi.y));
    const float sinTheta = sqrt(1.0f - cosTheta * cosTheta);
    const float3 h = float3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
    const float3 up = abs(n.y) < 0.999f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    const float3 tangent = normalize(cross(up, n));
    const float3 bitangent = cross(n, tangent);
    return normalize(tangent * h.x + bitangent * h.y + n * h.z);
}

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    const float2 uv = float2(input.texcoord.x * 2.0f - 1.0f, input.texcoord.y * 2.0f - 1.0f);
    const float3 n = normalize(CubeDirection(gParams.face, uv));
    if (gParams.roughness <= 0.0f)
    {
        return float4(gSource.SampleLevel(gSampler, n, 0.0f).rgb, 1.0f);
    }

    // 見る向き = 法線と考える（映り込みを1枚の絵で表すための近い扱い。Karis の split sum）
    const float alpha = gParams.roughness * gParams.roughness;
    float3 sum = 0.0f;
    float weight = 0.0f;
    const uint count = (uint)gParams.sampleCount;
    for (uint i = 0; i < count; ++i)
    {
        const float3 h = ImportanceSampleGgx(Hammersley(i, count), n, alpha);
        const float3 l = normalize(2.0f * dot(n, h) * h - n);
        const float NdotL = dot(n, l);
        if (NdotL > 0.0f)
        {
            // 太陽のような強すぎる1点がぽつぽつ残らないよう、上限を掛けてから足す
            sum += min(gSource.SampleLevel(gSampler, l, 0.0f).rgb, 32.0f) * NdotL;
            weight += NdotL;
        }
    }
    return float4(sum / max(weight, 1e-4f), 1.0f);
}
