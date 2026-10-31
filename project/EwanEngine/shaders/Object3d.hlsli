struct VertexShaderOutput
{
    float4 position : SV_POSITION;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
    float3 worldPosition : POSITION0;
    float3 cameraPos : POSITION1;
};

struct DirectionalLight
{
    float4 color;
    float3 direction;
    float intensity;
    // 空からの環境光（上を向いた面）。0 なら環境光なし
    float3 ambientSky;
    // 太陽の見かけの半径（ラジアン）。0 でくっきりした影
    float shadowSoftness;
    // 地面からの照り返し（下を向いた面）
    float3 ambientGround;
    // 0 = 影なし、1 = レイトレの影（RT_SHADOWS でコンパイルした版だけ）
    int shadowMode;
};

struct PointLight
{
    float4 color;
    float3 position;
    float intensity;
    float radius;
    float decay;
    float2 padding;
};

struct SpotLight
{
    float4 color;
    float3 position;
    float intensity;
    float3 direction;
    float distance;
    float decay;
    float cosAngle;
    float cosFalloffStart;
    int active;
};