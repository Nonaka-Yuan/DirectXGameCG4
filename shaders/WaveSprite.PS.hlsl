#include "Sprite.hlsli"

struct Material
{
    float4 color;
    float4x4 uvTransform;
    float time;
    float waveAmplitudeY;
    float waveFrequencyY;
    float waveAmplitudeX;
    float waveFrequencyX;
    float waterTopY; 
    float isReflection;
    float padding;
};

Texture2D<float4> gTexture : register(t0);
Texture2D<float4> gMyTexture : register(t1);

SamplerState gSampler : register(s0);

ConstantBuffer<Material> gMaterial : register(b0);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;
    
    // UVトランスフォームの適用
    float2 screenUV = input.position.xy / float2(1280.0f, 720.0f);
    
    // ----------------------------------------------------
    // 1. 共通の「波の歪み量（オフセット）」を計算
    // ----------------------------------------------------
    float waveOffsetY = sin(gMaterial.time + screenUV.x * gMaterial.waveFrequencyY) * gMaterial.waveAmplitudeY;
    float waveOffsetX = sin(gMaterial.time + screenUV.y * gMaterial.waveFrequencyX) * gMaterial.waveAmplitudeX;
    float2 offset = float2(waveOffsetX, waveOffsetY);
    
    // ====================================================
    // ★ 2. 水面境界のカット（空中の水を消す！）
    // ====================================================
    float waterTopUV_Y = gMaterial.waterTopY / 720.0f;
    
    // 実際の波打つ水面の高さを計算
    float actualWaterSurfaceY = waterTopUV_Y + waveOffsetY;
    
    // DirectXのUVは「上が0.0、下が1.0」。
    // ピクセルが水面より「上（Yが小さい）」なら、水は描画しない！
    if (screenUV.y < actualWaterSurfaceY)
    {
        discard; // 描画を完全にキャンセル
    }
    
    // ----------------------------------------------------
    // 3. 屈折（水中の透け）の色を取得
    // ----------------------------------------------------
    float2 refractUV = screenUV + offset;
    float4 refractColor = gTexture.Sample(gSampler, refractUV);
    
    // ----------------------------------------------------
    // 4. 反射（水面の映り込み）の色を取得
    // ----------------------------------------------------
    float2 reflectUV = screenUV;
    // Yを折り返す
    reflectUV.y = waterTopUV_Y - (screenUV.y - waterTopUV_Y);
    // 折り返した座標にも波の歪みを足す
    reflectUV += offset;
    float4 reflectColor = gTexture.Sample(gSampler, reflectUV);
    
    // ----------------------------------------------------
    // 5. 背景色として、屈折と反射を合成する
    // ----------------------------------------------------
    float4 bgColor = refractColor;
    
    if (gMaterial.isReflection > 0.5f)
    {
        // 反射ONのときは「屈折50% : 反射50%」でブレンド
        bgColor = lerp(refractColor, reflectColor, 0.5f);
    }
    
    // ----------------------------------------------------
    // 6. 水自身のテクスチャを合成
    // ----------------------------------------------------
    float4 transformedUV = mul(float4(input.texcoord, 0.0f, 1.0f), gMaterial.uvTransform);
    float4 myColor = gMyTexture.Sample(gSampler, transformedUV.xy + offset);
    float4 waterColor = myColor * gMaterial.color;
    
    output.color.rgb = lerp(bgColor.rgb, waterColor.rgb, waterColor.a);
    output.color.a = 1.0f;
    
    return output;
}