#include "Object3d.hlsli"

struct Material
{
    float4 color;
    int lightingMode;
    float shininess;
    float4x4 uvTransform;
    float environmentCoefficient;
    float3 padding;
};

struct ObjectColor
{
    float4 color;
};

Texture2D<float4> gTexture : register(t0);
TextureCube<float4> gEnvironmentTexture : register(t1);
SamplerState gSampler : register(s0);

ConstantBuffer<Material> gMaterial : register(b0);
ConstantBuffer<DirectionalLight> gDirectionalLight : register(b2);
ConstantBuffer<ObjectColor> gObjectColor : register(b3);
ConstantBuffer<PointLight> gPointLight : register(b4);
ConstantBuffer<SpotLight> gSpotLight : register(b5);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

#ifdef RT_SHADOWS
#include "RayTracedShadow.hlsli"
#endif

// ライティングモードに応じた拡散反射係数を計算するヘルパー関数
float CalculateDiffuseFactor(float NdotL, int lightingMode)
{
    if (lightingMode == 1)
    {
        // Lambert（通常のランバート反射）
        return saturate(NdotL);
    }
    else if (lightingMode == 2)
    {
        // Half Lambert（Valve方式：陰影を柔らかくする）
        return pow(saturate(NdotL * 0.5f + 0.5f), 2.0f);
    }
    return 0.0f;
}

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;
    
    float4 transformedUV = mul(float4(input.texcoord, 0.0f, 1.0f), gMaterial.uvTransform);
    float4 textureColor = gTexture.Sample(gSampler, transformedUV.xy);
    
    if (gMaterial.lightingMode != 0) // ★変更
    {
        float3 normal = normalize(input.normal);
        float3 viewDir = normalize(input.cameraPos - input.worldPosition);

        // ==========================================
        // 平行光源 (Directional Light) の計算
        // ==========================================
        float3 dirLightDir = normalize(-gDirectionalLight.direction);
        float NdotL_dir = dot(normal, dirLightDir);
        float cos_dir = CalculateDiffuseFactor(NdotL_dir, gMaterial.lightingMode); // ★変更
        float3 diffuseDir = gDirectionalLight.color.rgb * cos_dir * gDirectionalLight.intensity;
        
        float3 specularDir = float3(0.0f, 0.0f, 0.0f);
        if (gMaterial.shininess > 0.0f)
        {
            float3 halfDir = normalize(dirLightDir + viewDir);
            float NdotH_dir = max(dot(normal, halfDir), 0.0f);
            specularDir = pow(NdotH_dir, gMaterial.shininess) * gDirectionalLight.color.rgb * gDirectionalLight.intensity;
        }

#ifdef RT_SHADOWS
        // 太陽の光が届かない所は、太陽の光（拡散とハイライト）を消す。太陽の裏を向いた面は光線を飛ばさない（どうせ暗い）
        if (gDirectionalLight.shadowMode == 1 && NdotL_dir > 0.0f)
        {
            const float visibility = SunVisibility(input.worldPosition, normal, dirLightDir, gDirectionalLight.shadowSoftness, input.position.xy);
            diffuseDir *= visibility;
            specularDir *= visibility;
        }
#endif

        // ==========================================
        // 点光源 (Point Light) の計算
        // ==========================================
        float3 pointLightVector = gPointLight.position - input.worldPosition;
        float distance = length(pointLightVector);
        float3 pointLightDir = normalize(pointLightVector);
        
        float factor = pow(saturate(-distance / gPointLight.radius + 1.0f), gPointLight.decay);

        float NdotL_point = dot(normal, pointLightDir);
        float cos_point = CalculateDiffuseFactor(NdotL_point, gMaterial.lightingMode); // ★変更
        float3 diffusePoint = gPointLight.color.rgb * cos_point * gPointLight.intensity * factor;

        float3 specularPoint = float3(0.0f, 0.0f, 0.0f);
        if (gMaterial.shininess > 0.0f)
        {
            float3 halfDirPoint = normalize(pointLightDir + viewDir);
            float NdotH_point = max(dot(normal, halfDirPoint), 0.0f);
            specularPoint = pow(NdotH_point, gMaterial.shininess) * gPointLight.color.rgb * gPointLight.intensity * factor;
        }

        // ==========================================
        // スポットライト (Spot Light) の計算
        // ==========================================
        float3 diffuseSpot = float3(0.0f, 0.0f, 0.0f);
        float3 specularSpot = float3(0.0f, 0.0f, 0.0f);

        if (gSpotLight.active != 0)
        {
            float3 spotLightVector = gSpotLight.position - input.worldPosition;
            float spotDistance = length(spotLightVector);
            float3 spotLightDir = normalize(spotLightVector);
            
            float distFactor = pow(saturate(-spotDistance / gSpotLight.distance + 1.0f), gSpotLight.decay);
            float angleCos = dot(spotLightDir, normalize(-gSpotLight.direction));
            float angleFactor = smoothstep(gSpotLight.cosAngle, gSpotLight.cosFalloffStart, angleCos);
            float spotFactor = distFactor * angleFactor;

            if (spotFactor > 0.0f)
            {
                float NdotL_spot = dot(normal, spotLightDir);
                float cos_spot = CalculateDiffuseFactor(NdotL_spot, gMaterial.lightingMode); // ★変更
                diffuseSpot = gSpotLight.color.rgb * cos_spot * gSpotLight.intensity * spotFactor;

                if (gMaterial.shininess > 0.0f)
                {
                    float3 halfDirSpot = normalize(spotLightDir + viewDir);
                    float NdotH_spot = max(dot(normal, halfDirSpot), 0.0f);
                    specularSpot = pow(NdotH_spot, gMaterial.shininess) * gSpotLight.color.rgb * gSpotLight.intensity * spotFactor;
                }
            }
        }
        
        // 空からの環境光: 上を向いた面ほど空の色、下を向いた面ほど地面の照り返し（影の中もこれで真っ黒にならない）
        float3 ambient = lerp(gDirectionalLight.ambientGround, gDirectionalLight.ambientSky, normal.y * 0.5f + 0.5f);

        float3 totalDiffuse = diffuseDir + diffusePoint + diffuseSpot + ambient;
        float3 totalSpecular = specularDir + specularPoint + specularSpot;

        output.color.rgb = gMaterial.color.rgb * textureColor.rgb * totalDiffuse + totalSpecular;
        output.color.a = gMaterial.color.a * textureColor.a;
        
        output.color.rgb *= gObjectColor.color.rgb;
        output.color.a *= gObjectColor.color.a;
    }
    else
    {
        output.color = gMaterial.color * textureColor * gObjectColor.color;
    }
    
    float3 cameraToPosition = normalize(input.worldPosition - input.cameraPos);
    float3 reflectedVector = reflect(cameraToPosition, normalize(input.normal));
    float4 environmentColor = gEnvironmentTexture.Sample(gSampler, reflectedVector);
    output.color.rgb += environmentColor.rgb * gMaterial.environmentCoefficient;
    
    if (textureColor.a <= 0.5f)
    {
        discard;
    }
    if (textureColor.a == 0.0f)
    {
        discard;
    }
    if (output.color.a == 0.0f)
    {
        discard;
    }
    
    return output;
}