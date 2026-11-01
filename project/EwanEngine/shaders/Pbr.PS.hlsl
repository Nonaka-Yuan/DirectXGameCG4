#include "Object3d.hlsli"

// PBR（金属っぽさ・ざらつき方式。glTF と同じ）。光の計算はすべて線形の明るさで行い、丸めるのは最後のトーンマップ。
//
// - 直接光（太陽）: Cook-Torrance。ハイライトの形は GGX、陰り（マイクロな凸凹どうしの影）は Smith、
//   見る角度で反射が強まるのは Schlick のフレネル。拡散は Lambert で、金属は拡散しない。
// - 環境光: 拡散は空の色（上・下の2色）。映り込みは環境の立方体の絵を、ざらつきに応じてぼかした段から読む。
//   映り込みの強さ（フレネルと陰りの平均）は表（LUT）を使わず、近い式（Karis のモバイル向け）で出す。
// - 法線マップ: 頂点に接線が無いので、画面上の位置と UV の変わり方から接線の向きを作る（Schüler の cotangent frame）。
// - テクスチャの色（色・自分で光る色）は sRGB で保存されているので、線形に直してから使う。

struct PbrMaterial
{
    float4 baseColor;       // 線形。テクスチャの色に掛ける
    float3 emissive;        // 線形・強さ込み
    float metallic;
    float roughness;
    float normalScale;
    float occlusionStrength;
    uint textureFlags;      // 1 = 金属/ざらつき、2 = 法線、4 = 自分で光る、8 = 遮蔽
};

struct SceneLighting
{
    float environmentIntensity; // 映り込みと環境光の強さ
    float environmentMaxMip;    // 環境の立方体の絵のいちばん小さい段（ざらつき 1 で読む段）
    int environmentMode;        // 0 = 空の2色だけ、1 = 環境の立方体の絵も使う
    int lightCount;             // 点光源・スポットライトの数（gLights の長さ）
    float aoRadius;             // AO の光線の長さ（0 で AO なし。レイトレの版だけ）
    int aoSamples;              // AO の光線の本数
    float aoStrength;           // AO で暗くする強さ（0〜1）
    float pad;
};

// 点光源とスポットライト（RenderSystem が毎フレーム並べる）
struct LocalLight
{
    float3 position;
    float range;      // ここで明るさが 0 になる
    float3 radiance;  // 色（線形）× 強さ
    int type;         // 0 = 点光源、1 = スポットライト
    float3 direction; // スポットライトが向く向き
    float cosOuter;   // 円すいの外側（ここで 0）
    float cosInner;   // 円すいの内側（ここまで同じ明るさ）
    int shadows;
    float2 pad;
};

ConstantBuffer<PbrMaterial> gMaterial : register(b0);
ConstantBuffer<DirectionalLight> gDirectionalLight : register(b2);
ConstantBuffer<SceneLighting> gSceneLighting : register(b3);

Texture2D<float4> gBaseColorTexture : register(t0);
Texture2D<float4> gMetallicRoughnessTexture : register(t3);
Texture2D<float4> gNormalTexture : register(t4);
Texture2D<float4> gEmissiveTexture : register(t5);
Texture2D<float4> gOcclusionTexture : register(t6);
TextureCube<float4> gEnvironment : register(t7);
StructuredBuffer<LocalLight> gLights : register(t8);
SamplerState gSampler : register(s0);

#ifdef RT_SHADOWS
#include "RayTracedShadow.hlsli"
#endif

static const float kPi = 3.14159265f;

float3 SrgbToLinear(float3 c)
{
    return select(c <= 0.04045f, c / 12.92f, pow((max(c, 0.0f) + 0.055f) / 1.055f, 2.4f));
}

// 画面上の位置と UV の変わり方から、接線・従接線・法線の組を作る
float3x3 CotangentFrame(float3 normal, float3 position, float2 uv)
{
    const float3 dp1 = ddx(position);
    const float3 dp2 = ddy(position);
    const float2 duv1 = ddx(uv);
    const float2 duv2 = ddy(uv);
    const float3 dp2perp = cross(dp2, normal);
    const float3 dp1perp = cross(normal, dp1);
    const float3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
    const float3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;
    const float invMax = rsqrt(max(max(dot(tangent, tangent), dot(bitangent, bitangent)), 1e-20f));
    return float3x3(tangent * invMax, bitangent * invMax, normal);
}

// GGX（ハイライトの形）。ざらつきが大きいほど広く低い山
float DistributionGgx(float NdotH, float alpha)
{
    const float a2 = alpha * alpha;
    const float d = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    return a2 / (kPi * d * d);
}

// Smith の陰り（高さの相関あり）。式の形の都合で 1/(4 NdotL NdotV) も含んでいる
float VisibilitySmithGgx(float NdotV, float NdotL, float alpha)
{
    const float a2 = alpha * alpha;
    const float v = NdotL * sqrt(NdotV * NdotV * (1.0f - a2) + a2);
    const float l = NdotV * sqrt(NdotL * NdotL * (1.0f - a2) + a2);
    return 0.5f / max(v + l, 1e-5f);
}

float3 FresnelSchlick(float3 f0, float VdotH)
{
    return f0 + (1.0f - f0) * pow(1.0f - VdotH, 5.0f);
}

// 環境の映り込みの強さ（フレネルと陰りを、いろいろな向きで平均したもの）を近い式で
float3 EnvironmentBrdf(float3 f0, float roughness, float NdotV)
{
    const float4 c0 = float4(-1.0f, -0.0275f, -0.572f, 0.022f);
    const float4 c1 = float4(1.0f, 0.0425f, 1.04f, -0.04f);
    const float4 r = roughness * c0 + c1;
    const float a004 = min(r.x * r.x, exp2(-9.28f * NdotV)) * r.x + r.y;
    const float2 ab = float2(-1.04f, 1.04f) * a004 + r.zw;
    return f0 * ab.x + ab.y;
}

// 1つの光からの光（Cook-Torrance）。radiance は面に届く光の色×強さ
float3 DirectLight(float3 normal, float3 toCamera, float NdotV, float3 toLight, float3 radiance, float3 f0, float3 diffuseColor, float alpha)
{
    const float NdotL = saturate(dot(normal, toLight));
    const float3 halfway = normalize(toLight + toCamera);
    const float NdotH = saturate(dot(normal, halfway));
    const float VdotH = saturate(dot(toCamera, halfway));
    const float3 fresnel = FresnelSchlick(f0, VdotH);
    const float3 specular = DistributionGgx(NdotH, alpha) * VisibilitySmithGgx(NdotV, NdotL, alpha) * fresnel;
    const float3 diffuse = (1.0f - fresnel) * diffuseColor / kPi;
    // 光の強さ 1 の白い光で、白い面の拡散が NdotL になるよう π を掛ける（前の Lambert と明るさをそろえる）
    return (diffuse + specular) * radiance * kPi * NdotL;
}

// 点光源・スポットライトの弱まり方。距離の2乗で弱め、range の手前でなめらかに 0 にする（UE と同じ形）
float DistanceFalloff(float distance, float range)
{
    const float ratio = distance / max(range, 1e-4f);
    const float window = saturate(1.0f - ratio * ratio * ratio * ratio);
    return window * window / (distance * distance + 1.0f);
}

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    const float2 uv = input.texcoord;
    float4 baseColor = gMaterial.baseColor;
    const float4 baseSample = gBaseColorTexture.Sample(gSampler, uv);
    baseColor *= float4(SrgbToLinear(baseSample.rgb), baseSample.a);

    float metallic = gMaterial.metallic;
    float roughness = gMaterial.roughness;
    if ((gMaterial.textureFlags & 1) != 0)
    {
        const float4 mr = gMetallicRoughnessTexture.Sample(gSampler, uv);
        roughness *= mr.g;
        metallic *= mr.b;
    }
    // ざらつき 0 はハイライトが点になってちらつくので、少しだけ残す
    roughness = clamp(roughness, 0.045f, 1.0f);
    metallic = saturate(metallic);
    const float alpha = roughness * roughness;

    float3 normal = normalize(input.normal);
    if ((gMaterial.textureFlags & 2) != 0)
    {
        float3 tangentNormal = gNormalTexture.Sample(gSampler, uv).xyz * 2.0f - 1.0f;
        tangentNormal.xy *= gMaterial.normalScale;
        normal = normalize(mul(tangentNormal, CotangentFrame(normal, input.worldPosition, uv)));
    }

    const float3 toCamera = normalize(input.cameraPos - input.worldPosition);
    const float NdotV = max(dot(normal, toCamera), 1e-4f);
    // 金属でない物の反射は 4%。金属は自分の色で反射する
    const float3 f0 = lerp(0.04f, baseColor.rgb, metallic);
    const float3 diffuseColor = baseColor.rgb * (1.0f - metallic);

    // --- 太陽 ---
    float3 color = 0.0f;
    const float3 toSun = normalize(-gDirectionalLight.direction);
    const float NdotL = dot(normal, toSun);
    if (NdotL > 0.0f)
    {
        float visibility = 1.0f;
#ifdef RT_SHADOWS
        if (gDirectionalLight.shadowMode == 1)
        {
            visibility = SunVisibility(input.worldPosition, normalize(input.normal), toSun, gDirectionalLight.shadowSoftness, input.position.xy);
        }
#endif
        const float3 radiance = SrgbToLinear(gDirectionalLight.color.rgb) * gDirectionalLight.intensity;
        color += DirectLight(normal, toCamera, NdotV, toSun, radiance, f0, diffuseColor, alpha) * visibility;
    }

    // --- 点光源・スポットライト ---
    for (int i = 0; i < gSceneLighting.lightCount; ++i)
    {
        const LocalLight light = gLights[i];
        const float3 offset = light.position - input.worldPosition;
        const float distance = length(offset);
        if (distance >= light.range || distance <= 1e-4f) { continue; }
        const float3 toLight = offset / distance;
        if (dot(normal, toLight) <= 0.0f) { continue; }
        float attenuation = DistanceFalloff(distance, light.range);
        if (light.type == 1)
        {
            // 円すいの内側から外側へなめらかに暗くする
            attenuation *= smoothstep(light.cosOuter, light.cosInner, dot(-toLight, light.direction));
        }
        if (attenuation <= 0.0f) { continue; }
#ifdef RT_SHADOWS
        if (light.shadows != 0 && gDirectionalLight.shadowMode == 1)
        {
            attenuation *= LocalLightVisibility(input.worldPosition, normalize(input.normal), toLight, distance);
        }
#endif
        color += DirectLight(normal, toCamera, NdotV, toLight, light.radiance * attenuation, f0, diffuseColor, alpha);
    }

    // --- 環境光 ---
    float occlusion = 1.0f;
    if ((gMaterial.textureFlags & 8) != 0)
    {
        occlusion = lerp(1.0f, gOcclusionTexture.Sample(gSampler, uv).r, gMaterial.occlusionStrength);
    }
#ifdef RT_SHADOWS
    if (gSceneLighting.aoRadius > 0.0f && gDirectionalLight.shadowMode == 1)
    {
        const float ao = AmbientVisibility(input.worldPosition, normalize(input.normal), gSceneLighting.aoRadius, gSceneLighting.aoSamples, input.position.xy);
        occlusion *= lerp(1.0f, ao, gSceneLighting.aoStrength);
    }
#endif
    const float3 reflected = reflect(-toCamera, normal);
    const float3 environmentBrdf = EnvironmentBrdf(f0, roughness, NdotV);
    float3 irradiance = lerp(gDirectionalLight.ambientGround, gDirectionalLight.ambientSky, normal.y * 0.5f + 0.5f);
    float3 prefiltered = lerp(gDirectionalLight.ambientGround, gDirectionalLight.ambientSky, reflected.y * 0.5f + 0.5f);
    if (gSceneLighting.environmentMode == 1)
    {
        // 拡散はいちばんぼかした段を法線の向きで、映り込みはざらつきに応じた段を反射の向きで読む
        irradiance = gEnvironment.SampleLevel(gSampler, normal, gSceneLighting.environmentMaxMip).rgb * gSceneLighting.environmentIntensity;
        prefiltered = gEnvironment.SampleLevel(gSampler, reflected, roughness * gSceneLighting.environmentMaxMip).rgb * gSceneLighting.environmentIntensity;
    }
    color += (diffuseColor * irradiance + prefiltered * environmentBrdf) * occlusion;

    // --- 自分で光る ---
    float3 emissive = gMaterial.emissive;
    if ((gMaterial.textureFlags & 4) != 0)
    {
        emissive *= SrgbToLinear(gEmissiveTexture.Sample(gSampler, uv).rgb);
    }
    color += emissive;

    return float4(color, baseColor.a);
}
