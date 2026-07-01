#include "Object3d.hlsli"

// 1. ワールド変換行列 (b1)
struct WorldTransform
{
    float4x4 World;
    float4x4 WorldInverseTranspose;
};
ConstantBuffer<WorldTransform> gWorldTransform : register(b1);

// 2. カメラ (b2に追加)
struct Camera
{
    float4x4 View;
    float4x4 Projection;
    float3 cameraPos;
};
ConstantBuffer<Camera> gCamera : register(b2);

struct VertexShaderInput
{
    float4 position : POSITION0;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
};


VertexShaderOutput main(VertexShaderInput input)
{
    VertexShaderOutput output;
    
    // ① 頂点にワールド行列を掛ける (Local -> World)
    float4 worldPos = mul(input.position, gWorldTransform.World);
    // ② ビュー行列を掛ける (World -> View)
    float4 viewPos = mul(worldPos, gCamera.View);
    // ③ プロジェクション行列を掛ける (View -> Screen)
    output.position = mul(viewPos, gCamera.Projection);
    
    output.texcoord = input.texcoord;
    
    // 法線はワールド行列だけを掛ける（これが正しいライティングの計算になります！）
    output.normal = normalize(mul(input.normal, (float3x3) gWorldTransform.WorldInverseTranspose));
    
    output.worldPosition = worldPos.xyz;
    output.cameraPos = gCamera.cameraPos;
    
    return output;
}