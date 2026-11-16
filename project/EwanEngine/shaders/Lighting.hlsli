#include "Object3d.hlsli"

// ECS の物の描き方（Pbr・Toon・Phong・Unlit）で共有する物。4つはルートパラメータの並びも同じ（RenderSystem::Draw が設定する）。
// - 材質の定数（PbrMaterial）は C++ の PbrMaterialConstants（ECS/Systems.cpp）と1対1。片方を変えたらもう片方も
// - テクスチャの色は sRGB で保存されているので、線形に直してから使う

struct PbrMaterial
{
    float4 baseColor;       // 線形。テクスチャの色に掛ける
    float3 emissive;        // 線形・強さ込み
    float metallic;
    float roughness;
    float normalScale;
    float occlusionStrength;
    uint textureFlags;      // 1 = 金属/ざらつき、2 = 法線、4 = 自分で光る、8 = 遮蔽
    // ---- ここから Toon・Phong の値（Pbr は読まない） ----
    float4 shadeColor;      // トゥーンの影の側に掛ける色（線形）。a は使わない
    float4 rimColor;        // 縁の光（線形・強さ込み）。a = 細さ（rimPower）
    float toonSteps;        // 明るさの段の数
    float toonSmoothness;   // 段の境目のぼかし（段の幅に対する割合）
    float shininess;        // Phong のハイライトの鋭さ
    float specularStrength; // Phong のハイライトの強さ
    // ---- ここから Toon の網点・斜線（Pbr・Phong・Unlit は読まない） ----
    float4 inkColor; // いちばん暗い段に模様を付けたときの線の色（線形）。a は使わない
    uint bandFills; // 段ごとの塗り方。段 i は (bandFills >> (i * 2)) & 3（0 = 塗りつぶし、1 = 網点、2 = 斜線）
    float halftoneSize; // 網点の間隔（画面の高さ 1080 の画素）
    float halftoneAngle; // 網点の向き（度）
    float halftoneDot; // 点の直径（間隔に対する割合）
    float hatchSpacing; // 斜線の間隔（画面の高さ 1080 の画素）
    float hatchWidth; // 斜線の太さ（間隔に対する割合）
    float hatchAngle; // 斜線の向き（度）
    float patternPad;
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
    float viewportHeight;       // 描いている絵の高さ（画素）。網点・斜線の大きさを 1080 基準にそろえる
    float4 fogColor;            // rgb = 霧の色（線形 × 明るさ。空の色を使うときは明るさだけ）、a = いちばん濃いときの割合
    float fogDensity;           // 基準の高さでの濃さ（1 m あたり）
    float fogHeightFalloff;     // 上へ行くほど薄くなる速さ（0 = 高さに関係なく同じ）
    float fogBaseHeight;        // 濃さが fogDensity になる高さ
    float fogStartDistance;     // カメラからこの距離までは霧なし
    int fogMode;                // 0 = 霧なし、1 = 決めた色、2 = 空の色
    float3 fogPad;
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

// 点光源・スポットライトの弱まり方。距離の2乗で弱め、range の手前でなめらかに 0 にする（UE と同じ形）
float DistanceFalloff(float distance, float range)
{
    const float ratio = distance / max(range, 1e-4f);
    const float window = saturate(1.0f - ratio * ratio * ratio * ratio);
    return window * window / (distance * distance + 1.0f);
}

// ===== ここから下は Toon・Phong・Unlit が使う下ごしらえ（Pbr は自分で同じことをしている） =====

struct ShadeInput
{
    float4 baseColor; // 線形（材質の色 × テクスチャの色）
    float3 normal;    // 法線マップを掛けた後
    float3 toCamera;
    float2 uv;
};

// 色と法線を読む
ShadeInput ReadShadeInput(VertexShaderOutput input)
{
    ShadeInput s;
    s.uv = input.texcoord;
    const float4 baseSample = gBaseColorTexture.Sample(gSampler, s.uv);
    s.baseColor = gMaterial.baseColor * float4(SrgbToLinear(baseSample.rgb), baseSample.a);
    s.normal = normalize(input.normal);
    if ((gMaterial.textureFlags & 2) != 0)
    {
        float3 tangentNormal = gNormalTexture.Sample(gSampler, s.uv).xyz * 2.0f - 1.0f;
        tangentNormal.xy *= gMaterial.normalScale;
        s.normal = normalize(mul(tangentNormal, CotangentFrame(s.normal, input.worldPosition, s.uv)));
    }
    s.toCamera = normalize(input.cameraPos - input.worldPosition);
    return s;
}

// 太陽の色（線形）× 強さ
float3 SunRadiance()
{
    return SrgbToLinear(gDirectionalLight.color.rgb) * gDirectionalLight.intensity;
}

// 太陽の光が届く割合（レイトレの影が無ければ 1）
float SunShadow(VertexShaderOutput input, float3 toSun)
{
#ifdef RT_SHADOWS
    if (gDirectionalLight.shadowMode == 1)
    {
        return SunVisibility(input.worldPosition, normalize(input.normal), toSun, gDirectionalLight.shadowSoftness, input.position.xy);
    }
#endif
    return 1.0f;
}

// 点光源・スポットライト1つの弱まり（距離・円すい・影）。届かなければ 0。toLight に光への向きを入れる
float LocalAttenuation(LocalLight light, VertexShaderOutput input, float3 normal, out float3 toLight)
{
    toLight = float3(0.0f, 1.0f, 0.0f);
    const float3 offset = light.position - input.worldPosition;
    const float distance = length(offset);
    if (distance >= light.range || distance <= 1e-4f) { return 0.0f; }
    toLight = offset / distance;
    if (dot(normal, toLight) <= 0.0f) { return 0.0f; }
    float attenuation = DistanceFalloff(distance, light.range);
    if (light.type == 1)
    {
        // 円すいの内側から外側へなめらかに暗くする
        attenuation *= smoothstep(light.cosOuter, light.cosInner, dot(-toLight, light.direction));
    }
#ifdef RT_SHADOWS
    if (attenuation > 0.0f && light.shadows != 0 && gDirectionalLight.shadowMode == 1)
    {
        attenuation *= LocalLightVisibility(input.worldPosition, normalize(input.normal), toLight, distance);
    }
#endif
    return attenuation;
}

// direction の向きから来る環境光（空の2色か、焼いた空のいちばんぼかした段）
float3 AmbientFrom(float3 direction)
{
    if (gSceneLighting.environmentMode == 1)
    {
        return gEnvironment.SampleLevel(gSampler, direction, gSceneLighting.environmentMaxMip).rgb * gSceneLighting.environmentIntensity;
    }
    return lerp(gDirectionalLight.ambientGround, gDirectionalLight.ambientSky, direction.y * 0.5f + 0.5f);
}

// 環境光の遮られ方（遮蔽のテクスチャと、レイトレの AO）。1 = 遮られていない
float Occlusion(VertexShaderOutput input, float2 uv)
{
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
    return occlusion;
}

// 自分で光る色（線形・強さ込み）
float3 Emissive(float2 uv)
{
    float3 emissive = gMaterial.emissive;
    if ((gMaterial.textureFlags & 4) != 0)
    {
        emissive *= SrgbToLinear(gEmissiveTexture.Sample(gSampler, uv).rgb);
    }
    return emissive;
}

// ===== 霧 (Fog 部品)。4つの描き方の最後に ApplyFog を掛ける =====

// カメラからこの点までに通った霧で、霧の色になる割合
float FogAmount(float3 worldPosition,float3 cameraPosition)
{
    if (gSceneLighting.fogMode == 0) { return 0.0f; }
    const float3 ray = worldPosition - cameraPosition;
    const float distance = length(ray);
    const float inFog = distance - gSceneLighting.fogStartDistance;
    if (inFog <= 0.0f) { return 0.0f; }
    
    // 霧の中を通った区間の、始めと終わりの高さ
    const float startT = gSceneLighting.fogStartDistance / distance;
    const float h0 = cameraPosition.y + ray.y * startT - gSceneLighting.fogBaseHeight;
    const float h1 = worldPosition.y - gSceneLighting.fogBaseHeight;
    
    // 区間の平均の濃さ
    const float falloff = gSceneLighting.fogHeightFalloff;
    const float e0 = exp(min(-falloff * h0, 80.0f));
    const float e1 = exp(min(-falloff * h1, 80.0f));
    const float climb = falloff * (h1 - h0);
    const float average = abs(climb) > 1e-4f ? (e0 - e1) / climb : e0;
    
    // 通った量　→　見えなくなる割合
    const float opticalDepth = gSceneLighting.fogDensity * average * inFog;
    return min(1.0f - exp(-opticalDepth), gSceneLighting.fogColor.a);
}

// 霧の色（線形）。
float3 FogColor(float3 direction)
{
    if (gSceneLighting.fogMode == 2)
    {
        // 空の色: 焼いた空を、その向きで読む（細かい段を使い、後ろに見えている空と揃える）
        if (gSceneLighting.environmentMode == 1)
        {
            return gEnvironment.SampleLevel(gSampler, direction, min(1.0f, gSceneLighting.environmentMaxMip)).rgb * gSceneLighting.fogColor.rgb;
        }
        // 空が無いシーン
        return lerp(gDirectionalLight.ambientGround,gDirectionalLight.ambientSky,direction.y * 0.5f+0.5f) * gSceneLighting.fogColor.rgb;
    }
    return gSceneLighting.fogColor.rgb;

}

// 物の色に霧を掛ける
float3 ApplyFog(float3 color,float3 worldPosition,float3 cameraPosition)
{
    const float amount = FogAmount(worldPosition, cameraPosition);
    if (amount <= 0.0f) { return color; }
    const float3 fogColor = FogColor(normalize(worldPosition - cameraPosition));
    return lerp(color, fogColor, amount);
}
