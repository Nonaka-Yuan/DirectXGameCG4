#include "Lighting.hlsli"

// 昔ながらの描き方。拡散は Lambert（光の向きと面の向きの内積）、ハイライトは Blinn-Phong（半分の向きと面の向き）。
// 金属っぽさ・ざらつき・映り込みは見ない。ハイライトの鋭さは shininess、強さは specularStrength（Material の値）。

// 1つの光からの光。radiance は面に届く光の色 × 強さ
float3 PhongLight(ShadeInput s, float3 toLight, float3 radiance)
{
    const float NdotL = saturate(dot(s.normal, toLight));
    if (NdotL <= 0.0f) { return 0.0f; }
    const float3 halfway = normalize(toLight + s.toCamera);
    const float specular = pow(saturate(dot(s.normal, halfway)), max(gMaterial.shininess, 1.0f)) * gMaterial.specularStrength;
    return (s.baseColor.rgb * NdotL + specular) * radiance;
}

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    const ShadeInput s = ReadShadeInput(input);

    // --- 太陽 ---
    const float3 toSun = normalize(-gDirectionalLight.direction);
    float3 color = PhongLight(s, toSun, SunRadiance()) * SunShadow(input, toSun);

    // --- 点光源・スポットライト ---
    for (int i = 0; i < gSceneLighting.lightCount; ++i)
    {
        float3 toLight;
        const float attenuation = LocalAttenuation(gLights[i], input, s.normal, toLight);
        if (attenuation <= 0.0f) { continue; }
        color += PhongLight(s, toLight, gLights[i].radiance * attenuation);
    }

    // --- 環境光（面の向きから） ---
    color += s.baseColor.rgb * AmbientFrom(s.normal) * Occlusion(input, s.uv);

    color += Emissive(s.uv);
    color = ApplyFog(color, input.worldPosition, input.cameraPos);
    
    return float4(color, s.baseColor.a);
}
