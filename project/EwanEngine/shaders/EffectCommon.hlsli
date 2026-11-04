// エフェクト（EffectSystem）の4つの描き方（Sprite・Ring・Model・Ribbon）で共有する物。
// VS は描き方ごとに別で、PS は EffectSurface.PS.hlsl の1つ。

// EffectSystem.cpp の SurfaceGpu と同じ並び（16 バイトずつ）。**片方を変えたらもう片方も**
struct Surface
{
    float4 color;     // 線形の色 × 明るさ、a は不透明度
    float4 uvRect;    // 絵の使う所（左上 xy・大きさ zw）。パラパラ漫画と絵の流れ
    float dissolve;   // 溶けて消える割合（0〜1）
    float edgeWidth;  // 溶ける縁の幅
    uint flags;
    float rimPower;   // 縁の光（0 で無し）
    float4 edge;      // xyz: 溶ける縁の色（線形 × 明るさ）、w: 縁の光の強さ
};

// flags
static const uint kFlagSoftCircle = 1u; // 絵が無いときの形: やわらかい丸（板）
static const uint kFlagSoftBand = 2u;   // 絵が無いときの形: 幅の真ん中が濃い帯（輪・帯）
static const uint kFlagVelocity = 4u;   // 板を動く向きに伸ばす（VS だけ）
static const uint kFlagRimAlpha = 8u;   // 縁ほど不透明
static const uint kFlagHasNormal = 16u; // 法線がある（縁の光を計算できる）

// EffectSystem.cpp の CameraGpu と同じ並び
struct Camera
{
    float4x4 viewProjection;
    float3 right;
    float time;     // 使っていない
    float3 up;
    float pad1;
    float3 position;
    float pad2;
};
ConstantBuffer<Camera> gCamera : register(b0);

struct VertexShaderOutput
{
    float4 position : SV_POSITION;
    float2 shapeUV : TEXCOORD0; // 形の中の 0〜1（やわらかい形・溶ける模様に使う）
    float2 uv : TEXCOORD1;      // 絵を読む所
    float4 color : COLOR0;
    float3 worldPosition : TEXCOORD2;
    float3 worldNormal : NORMAL0;
    nointerpolation float4 dissolve : TEXCOORD3; // x 割合・y 縁の幅・z 縁の光の鋭さ・w 縁の光の強さ
    nointerpolation float3 edgeColor : TEXCOORD4;
    nointerpolation uint flags : FLAGS0;
    nointerpolation uint textureIndex : TEXINDEX0; // GPU で動かす粒の絵（SRV のヒープの番号）。ほかの描き方は使わない
};

/// 形の中の位置と Surface から、VS の答えの共通の所を埋める
void FillSurface(inout VertexShaderOutput o, Surface s, float2 shapeUV)
{
    o.shapeUV = shapeUV;
    o.uv = s.uvRect.xy + shapeUV * s.uvRect.zw;
    o.color = s.color;
    o.dissolve = float4(s.dissolve, s.edgeWidth, s.rimPower, s.edge.w);
    o.edgeColor = s.edge.xyz;
    o.flags = s.flags;
    o.textureIndex = 0u;
}
