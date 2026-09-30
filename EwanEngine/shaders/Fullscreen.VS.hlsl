#include "Fullscreen.hlsli"

// 画面全体を覆う「大きな三角形」を頂点バッファ無しで作る。
//
// 四角形（三角形2枚）で覆うと対角線上のピクセルが2回評価されるので、
// NDC(-1〜1)より一回り大きい三角形を1枚だけ描き、はみ出しはシザーに捨てさせる。
// 頂点バッファもInputLayoutも要らないため、呼び出し側は DrawInstanced(3, 1, 0, 0) だけでよい。
static const float4 kPositions[3] =
{
    float4(-1.0f, 1.0f, 0.0f, 1.0f),  // 左上
    float4(3.0f, 1.0f, 0.0f, 1.0f),   // 右上（画面の外）
    float4(-1.0f, -3.0f, 0.0f, 1.0f), // 左下（画面の外）
};

// NDCはY+が上、テクスチャはV+が下なので、Vは上下を反転させた向きで並べる
static const float2 kTexcoords[3] =
{
    float2(0.0f, 0.0f),
    float2(2.0f, 0.0f),
    float2(0.0f, 2.0f),
};

VertexShaderOutput main(uint vertexId : SV_VertexID)
{
    VertexShaderOutput output;
    output.position = kPositions[vertexId];
    output.texcoord = kTexcoords[vertexId];

    return output;
}
