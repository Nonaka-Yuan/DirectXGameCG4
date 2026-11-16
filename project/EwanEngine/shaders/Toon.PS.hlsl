#include "Lighting.hlsli"

// トゥーン（セル）。明るさを段に区切り、暗い側を「影の色」にする。輪郭に縁の光（リムライト）。
// 段の数・影の色・境目のぼかし・縁の光は Material の値（RenderSystem が PbrMaterial の後ろに詰める）。
// 金属っぽさ・ざらつき・映り込みは見ない。

// 0〜1 の明るさを steps 段に区切る（0, 1/steps, ..., 1）。いちばん近い段へ寄せ、境目だけ smoothness の幅でなめらかに
float ToonRamp(float lit, float steps, float smoothness)
{
    steps = max(steps, 1.0f);
    const float x = saturate(lit) * steps + 0.5f;  // +0.5: 段の真ん中で切り替わる（四捨五入）
    const float level = floor(x);
    const float t = smoothstep(0.0f, max(smoothness, 1e-4f), x - level);
    return saturate((level - 1.0f + t) / steps);
}

// 段の番号　(0 = 一番暗い　～　steps = 一番明るい)。
uint ToonLevel(float lit, float steps)
{
    steps = max(steps, 1.0f);
    return (uint) min(floor(saturate(lit) * steps + 0.5f), steps);
}

static const uint kFillSolid = 0;
static const uint kFillHalftone = 1;
static const uint kFillHatch = 2;

// 段の塗り方
uint BandFill(uint level)
{
    return (gMaterial.bandFills >> (level * 2)) & 3u;
}

// 画面の位置を直す
float2 ScreenPixel(float4 svPosition)
{
    return svPosition.xy * (1080.0f / max(gSceneLighting.viewportHeight, 1.0f));
}

float2 Rotate(float2 p,float degrees)
{
    float s, c;
    sincos(radians(degrees), s, c);
    return float2(c * p.x - s * p.y, s * p.x + c * p.y);
}

// 網点
float HalftoneMask(float2 pixel)
{
    const float cell = max(gMaterial.halftoneSize, 2.0f);
    const float2 q = Rotate(pixel,gMaterial.halftoneAngle) / cell;
    const float distance = length(frac(q) - 0.5f) * cell;
    const float radius = cell * 0.5f * gMaterial.halftoneDot;
    return 1.0f - smoothstep(radius - 0.75f, radius + 0.75f, distance);
}

// 斜線
float HatchMask(float2 pixel)
{
    const float spacing = max(gMaterial.hatchSpacing, 2.0f);
    const float v = Rotate(pixel, gMaterial.hatchAngle).y / spacing;
    const float distance = abs(frac(v) - 0.5f) * spacing; // 線の真ん中からの距離（画素）
    const float halfWidth = spacing * gMaterial.hatchWidth * 0.5f;
    return 1.0f - smoothstep(halfWidth - 0.75f, halfWidth + 0.75f, distance);
}

float4 main(VertexShaderOutput input) : SV_TARGET0
{
    const ShadeInput s = ReadShadeInput(input);
    const float steps = gMaterial.toonSteps;
    const float smoothness = gMaterial.toonSmoothness;

    // --- 太陽: 段に区切った明るさで「影の色を掛けた色」と「そのままの色」を混ぜる ---
    const float3 toSun = normalize(-gDirectionalLight.direction);
    const float lit = saturate(dot(s.normal, toSun)) * SunShadow(input, toSun);
    const float band = ToonRamp(lit, steps, smoothness);
    float3 sunColor = s.baseColor.rgb * lerp(gMaterial.shadeColor.rgb, 1.0f, band);
    
    // --- 網点・斜線: その段の塗り方が模様なら、模様の所を「1つ暗い段の色」（いちばん暗い段はインクの色）にする ---
    const uint level = ToonLevel(lit, steps);
    const uint fill = BandFill(level);
    if (fill != kFillSolid)
    {
        const float2 pixel = ScreenPixel(input.position);
        const float mask = fill == kFillHalftone ? HalftoneMask(pixel) : HatchMask(pixel);
        const float3 ink = level > 0
            ? s.baseColor.rgb * lerp(gMaterial.shadeColor.rgb, 1.0f, (float) (level - 1) / max(steps,1.0f))
            : gMaterial.inkColor.rgb;
        sunColor = lerp(sunColor,ink,mask);
    }
    float3 color = sunColor * SunRadiance();

    // --- 点光源・スポットライト: 当たる明るさも段に区切って足す ---
    for (int i = 0; i < gSceneLighting.lightCount; ++i)
    {
        float3 toLight;
        const float attenuation = LocalAttenuation(gLights[i], input, s.normal, toLight);
        if (attenuation <= 0.0f) { continue; }
        const float localBand = ToonRamp(saturate(dot(s.normal, toLight)), steps, smoothness);
        color += s.baseColor.rgb * localBand * gLights[i].radiance * attenuation;
    }

    // --- 環境光: 向きでなだらかに変わると段がぼやけるので、上と下の平均の一色にする ---
    const float3 ambient = (AmbientFrom(float3(0.0f, 1.0f, 0.0f)) + AmbientFrom(float3(0.0f, -1.0f, 0.0f))) * 0.5f;
    color += s.baseColor.rgb * ambient * Occlusion(input, s.uv);

    // --- 縁の光: 見る向きと面が直角に近い所（輪郭の近く）。段と同じくくっきり区切る ---
    const float rim = pow(1.0f - saturate(dot(s.normal, s.toCamera)), max(gMaterial.rimColor.a, 0.01f));
    color += gMaterial.rimColor.rgb * smoothstep(0.5f - smoothness, 0.5f + smoothness, rim);

    color += Emissive(s.uv);
    color = ApplyFog(color, input.worldPosition, input.cameraPos);
    
    return float4(color, s.baseColor.a);
}
