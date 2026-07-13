
struct Vertex
{
    float4 position;
    float2 texcoord;
    float3 normal;
};
struct VertexInfluence
{
    float4 weight;
    int4 index;
};
struct SkinningInformation
{
    uint numVertices;
};
struct Well
{
    float4x4 skeltonSpaceMatrix;
    float4x4 skeltonSpaceInverseTransposeMatrix;
    
};

StructuredBuffer<Well> gMatrixPalette : register(t0);
StructuredBuffer<Vertex> gInputVertices : register(t1);
StructuredBuffer<VertexInfluence> gInfluences : register(t2);
RWStructuredBuffer<Vertex> gOutputVertices : register(u0);
ConstantBuffer<SkinningInformation> gSkinningInfomation : register(b0);


[numthreads(1024, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint vertexIndex = DTid.x;
    if (vertexIndex < gSkinningInfomation.numVertices)
    {
        // Skinning計算
        Vertex input = gInputVertices[vertexIndex];
        VertexInfluence influence = gInfluences[vertexIndex];
        
        // skinning後の頂点を計算
        Vertex skinned;
        skinned.texcoord = input.texcoord;
        
        skinned.position = mul(input.position, gMatrixPalette[influence.index.x].skeltonSpaceMatrix) * influence.weight.x;
        skinned.position += mul(input.position, gMatrixPalette[influence.index.y].skeltonSpaceMatrix) * influence.weight.y;
        skinned.position += mul(input.position, gMatrixPalette[influence.index.z].skeltonSpaceMatrix) * influence.weight.z;
        skinned.position += mul(input.position, gMatrixPalette[influence.index.w].skeltonSpaceMatrix) * influence.weight.w;
        skinned.position.w = 1.0f;

        skinned.normal = mul(input.normal, (float3x3) gMatrixPalette[influence.index.x].skeltonSpaceInverseTransposeMatrix) * influence.weight.x;
        skinned.normal += mul(input.normal, (float3x3) gMatrixPalette[influence.index.y].skeltonSpaceInverseTransposeMatrix) * influence.weight.y;
        skinned.normal += mul(input.normal, (float3x3) gMatrixPalette[influence.index.z].skeltonSpaceInverseTransposeMatrix) * influence.weight.z;
        skinned.normal += mul(input.normal, (float3x3) gMatrixPalette[influence.index.w].skeltonSpaceInverseTransposeMatrix) * influence.weight.w;
        skinned.normal = normalize(skinned.normal);

        // skinning後の頂点データを格納
        gOutputVertices[vertexIndex] = skinned;
        
    }
}