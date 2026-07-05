#include "Object3d.hlsli"

struct WorldTransform
{
    float4x4 World;
    float4x4 WorldInverseTranspose;
};
ConstantBuffer<WorldTransform> gWorldTransform : register(b1);

struct Camera
{
    float4x4 View;
    float4x4 Projection;
    float3 cameraPos;
};
ConstantBuffer<Camera> gCamera : register(b2);

struct Well
{
    float4x4 skeltonSpaceMatrix;
    float4x4 skeltonSpaceInverseTransposeMatrix;
};
StructuredBuffer<Well> gMatrixPalette : register(t0);

struct VertexShaderInput
{
    float4 position : POSITION0;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
    float4 weight : WEIGHT0;
    int4 index : INDEX0;
};

struct Skinned
{
    float4 position;
    float3 normal;
};

Skinned Skinning(VertexShaderInput input)
{
    Skinned skinned;

    skinned.position = mul(input.position, gMatrixPalette[input.index.x].skeltonSpaceMatrix) * input.weight.x;
    skinned.position += mul(input.position, gMatrixPalette[input.index.y].skeltonSpaceMatrix) * input.weight.y;
    skinned.position += mul(input.position, gMatrixPalette[input.index.z].skeltonSpaceMatrix) * input.weight.z;
    skinned.position += mul(input.position, gMatrixPalette[input.index.w].skeltonSpaceMatrix) * input.weight.w;
    skinned.position.w = 1.0f;

    skinned.normal = mul(input.normal, (float3x3) gMatrixPalette[input.index.x].skeltonSpaceInverseTransposeMatrix) * input.weight.x;
    skinned.normal += mul(input.normal, (float3x3) gMatrixPalette[input.index.y].skeltonSpaceInverseTransposeMatrix) * input.weight.y;
    skinned.normal += mul(input.normal, (float3x3) gMatrixPalette[input.index.z].skeltonSpaceInverseTransposeMatrix) * input.weight.z;
    skinned.normal += mul(input.normal, (float3x3) gMatrixPalette[input.index.w].skeltonSpaceInverseTransposeMatrix) * input.weight.w;
    skinned.normal = normalize(skinned.normal);

    return skinned;
}

VertexShaderOutput main(VertexShaderInput input)
{
    VertexShaderOutput output;
    Skinned skinned = Skinning(input); // SkeletonSpaceの頂点データが手に入る
    
    float4 worldPos = mul(skinned.position, gWorldTransform.World);
    float4 viewPos = mul(worldPos, gCamera.View);
    output.position = mul(viewPos, gCamera.Projection);

    output.texcoord = input.texcoord;
    output.normal = normalize(mul(skinned.normal, (float3x3) gWorldTransform.WorldInverseTranspose));
    output.worldPosition = worldPos.xyz;
    output.cameraPos = gCamera.cameraPos;

    return output;
}