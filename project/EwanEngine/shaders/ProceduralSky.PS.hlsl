#include "Fullscreen.hlsli"

// プロシージャルな空。画像を使わず、見ている向きごとに色を計算する。
//
// - mode 0（大気）: 太陽の光が大気の粒にぶつかって散らばる量を、見ている向きに沿って足し合わせる（1回の散乱だけ）。
//   空気の分子（レイリー散乱）は青い光ほどよく散らすので昼は青く、光が長い距離を通る夕方は赤い光だけが残る。
//   ちりや水滴（ミー散乱）は前へ強く散らすので、太陽のまわりが白く光る。
// - mode 1（グラデーション）: 天頂・地平線・地面の3色を向きで混ぜるだけ。
// - 雲: 決めた高さの平らな層に、ノイズで濃さを作る。風でフレームごとに流れる（時間は秒ではなくフレーム数で進める）。

struct SkyParams
{
    float4x4 inverseViewProjection;
    float3 cameraPosition;
    int mode;               // 1 の位: 0 = 大気、1 = グラデーション。2 の位: 太陽の円盤を描かない
    float3 sunDirection;    // 太陽へ向かう向き（長さ1）
    float sunIntensity;
    float3 sunColor;
    float sunCosRadius;     // 太陽の円盤の見かけの半径の cos
    float3 zenithColor;
    float exposure;
    float3 horizonColor;
    float cloudCoverage;    // 0〜1（雲の量）
    float3 groundColor;
    float cloudHeight;
    float2 cloudOffset;     // 風で流れた量（風 × フレーム数）
    float cloudScale;
    float cloudDensity;
    float3 cloudColor;
    int cloudsEnabled;
};

ConstantBuffer<SkyParams> gSky : register(b0);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

// 出す色は線形の HDR（1 を超えてよい）。丸めて画面の sRGB にするのは最後のトーンマップ（Tonemap.PS.hlsl）。
// JSON に書く色（グラデーションの3色・太陽・雲）は見た目どおりの sRGB なので、線形に直してから使う
float3 SrgbToLinear(float3 c)
{
    return select(c <= 0.04045f, c / 12.92f, pow((max(c, 0.0f) + 0.055f) / 1.055f, 2.4f));
}

// ---------------- 大気 ----------------

static const float kEarthRadius = 6360e3f;
static const float kAtmosphereRadius = 6420e3f;
static const float3 kBetaRayleigh = float3(5.8e-6f, 13.5e-6f, 33.1e-6f); // 青いほど散らす
static const float kBetaMie = 21e-6f;
static const float kRayleighHeight = 7994.0f; // 空気が薄くなっていく高さ
static const float kMieHeight = 1200.0f;
static const float kMieG = 0.76f;             // ミー散乱の前への偏り
// オゾンは光を散らさずに吸う（赤と青より緑を多く吸う）。無いと夕方の空が緑がかる。
// 本当は高さ 25km あたりに集まっているが、ここでは空気（レイリー）と同じ濃さの分布で近づける
static const float3 kBetaOzone = float3(0.650e-6f, 1.881e-6f, 0.085e-6f) * 1.5f;

// 球の中から外へ出るまでの距離（中にいる前提）。当たらなければ -1
float RaySphereExit(float3 origin, float3 dir, float radius)
{
    const float b = dot(origin, dir);
    const float c = dot(origin, origin) - radius * radius;
    const float d = b * b - c;
    if (d < 0.0f) { return -1.0f; }
    return -b + sqrt(d);
}

float3 Atmosphere(float3 dir, float3 sunDir)
{
    const float3 origin = float3(0.0f, kEarthRadius + 2.0f, 0.0f); // 地面に立っている
    float tMax = RaySphereExit(origin, dir, kAtmosphereRadius);
    // 地面に当たる向きは、地面までで止める
    const float b = dot(origin, dir);
    const float c = dot(origin, origin) - kEarthRadius * kEarthRadius;
    const float d = b * b - c;
    if (d > 0.0f && -b - sqrt(d) > 0.0f) { tMax = -b - sqrt(d); }

    const int kViewSamples = 16;
    const int kLightSamples = 8;
    const float segment = tMax / kViewSamples;
    float opticalRayleigh = 0.0f;
    float opticalMie = 0.0f;
    float3 sumRayleigh = 0.0f;
    float3 sumMie = 0.0f;
    const float mu = dot(dir, sunDir);
    const float phaseRayleigh = 3.0f / (16.0f * 3.14159265f) * (1.0f + mu * mu);
    const float phaseMie = 3.0f / (8.0f * 3.14159265f) * ((1.0f - kMieG * kMieG) * (1.0f + mu * mu))
        / ((2.0f + kMieG * kMieG) * pow(1.0f + kMieG * kMieG - 2.0f * kMieG * mu, 1.5f));

    for (int i = 0; i < kViewSamples; ++i)
    {
        const float3 p = origin + dir * (segment * (i + 0.5f));
        const float height = length(p) - kEarthRadius;
        const float hr = exp(-height / kRayleighHeight) * segment;
        const float hm = exp(-height / kMieHeight) * segment;
        opticalRayleigh += hr;
        opticalMie += hm;

        // その点から太陽までに光が通る大気の量
        const float lightLength = RaySphereExit(p, sunDir, kAtmosphereRadius);
        const float lightSegment = lightLength / kLightSamples;
        float lightRayleigh = 0.0f;
        float lightMie = 0.0f;
        bool blocked = false;
        for (int j = 0; j < kLightSamples; ++j)
        {
            const float3 q = p + sunDir * (lightSegment * (j + 0.5f));
            const float h = length(q) - kEarthRadius;
            if (h < 0.0f) { blocked = true; break; } // 地球の影
            lightRayleigh += exp(-h / kRayleighHeight) * lightSegment;
            lightMie += exp(-h / kMieHeight) * lightSegment;
        }
        if (blocked) { continue; }
        const float3 tau = (kBetaRayleigh + kBetaOzone) * (opticalRayleigh + lightRayleigh) + kBetaMie * 1.1f * (opticalMie + lightMie);
        const float3 attenuation = exp(-tau);
        sumRayleigh += attenuation * hr;
        sumMie += attenuation * hm;
    }
    return (sumRayleigh * kBetaRayleigh * phaseRayleigh + sumMie * kBetaMie * phaseMie) * gSky.sunIntensity;
}

// ---------------- 雲 ----------------

// 格子の点ごとの乱数（0〜1）。整数で計算する。小数の掛け算と frac で作ると、隣の格子と計算の丸め方が
// 違ったときに値が飛び、雲に真っすぐな切れ目が出る
float Hash(float2 cell)
{
    uint2 q = uint2(int2(cell)) * uint2(1597334673u, 3812015801u);
    uint n = (q.x ^ q.y) * 1597334673u;
    return float(n) * (1.0f / 4294967296.0f);
}

float ValueNoise(float2 p)
{
    const float2 i = floor(p);
    const float2 f = frac(p);
    const float2 u = f * f * (3.0f - 2.0f * f);
    return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), u.x), lerp(Hash(i + float2(0, 1)), Hash(i + float2(1, 1)), u.x), u.y);
}

float Fbm(float2 p)
{
    float value = 0.0f;
    float amplitude = 0.5f;
    for (int i = 0; i < 5; ++i)
    {
        value += ValueNoise(p) * amplitude;
        // 段ごとに少し回す。回さないと、どの段の格子も同じ向きにそろって、雲に真っすぐな筋が出る
        p = mul(float2x2(0.8f, -0.6f, 0.6f, 0.8f), p) * 2.03f + float2(17.1f, 9.3f);
        amplitude *= 0.5f;
    }
    return value;
}

// 雲の濃さ（0〜1）と色。見ている向きが上を向いていなければ雲は無い
float4 Clouds(float3 dir, float3 sunDir)
{
    if (gSky.cloudsEnabled == 0 || dir.y <= 0.01f) { return 0.0f; }
    const float t = (gSky.cloudHeight - gSky.cameraPosition.y) / dir.y;
    const float2 world = gSky.cameraPosition.xz + dir.xz * t;
    const float2 uv = world / 1000.0f * gSky.cloudScale + gSky.cloudOffset;
    const float n = Fbm(uv);
    float density = saturate((n - (1.0f - gSky.cloudCoverage)) / max(gSky.cloudCoverage, 0.05f)) * gSky.cloudDensity;
    // 地平線の近くは遠くて薄く見えるので、だんだん消す
    density *= saturate(dir.y * 6.0f);
    // 太陽が低いと赤く、沈むと暗く。太陽の側は明るい
    const float day = saturate(sunDir.y * 5.0f + 0.25f);
    const float3 sunsetTint = lerp(float3(1.0f, 0.55f, 0.35f), float3(1.0f, 1.0f, 1.0f), saturate(sunDir.y * 4.0f));
    const float towardSun = pow(saturate(dot(dir, sunDir)), 8.0f);
    // 濃い所ほど下側が影になる
    const float3 lit = SrgbToLinear(gSky.cloudColor) * sunsetTint * (0.95f + 0.3f * towardSun) * lerp(1.0f, 0.75f, saturate(n * 1.5f - 0.5f));
    return float4(lit * lerp(0.08f, 1.0f, day), density);
}

PixelShaderOutput main(VertexShaderOutput input)
{
    // 画面の点 → ワールドの向き（ビュー×射影の逆で、遠い面の点を戻す）
    const float2 ndc = float2(input.texcoord.x * 2.0f - 1.0f, 1.0f - input.texcoord.y * 2.0f);
    const float4 farPoint = mul(float4(ndc, 1.0f, 1.0f), gSky.inverseViewProjection);
    const float3 dir = normalize(farPoint.xyz / farPoint.w - gSky.cameraPosition);
    const float3 sunDir = normalize(gSky.sunDirection);
    const float cosToSun = dot(dir, sunDir);

    float3 color;
    // mode の 1 の位: グラデーション。2 の位: 太陽の円盤を描かない（映り込み用に焼くとき。太陽の光は直接光で別に足すので）
    const bool drawSunDisk = (gSky.mode & 2) == 0;
    if ((gSky.mode & 1) == 0)
    {
        // 地平線より下は、光線が地面に当たって空が暗くなる。ゲームでは地平線の下も見えるので、
        // 地平線の空の色から、空の光に照らされた地面の色へ混ぜる
        const float3 horizonDir = normalize(float3(dir.x, max(dir.y, 0.0f) + 0.001f, dir.z));
        color = Atmosphere(horizonDir, sunDir);
        if (dir.y < 0.0f)
        {
            // 地面を照らすのは、空の光と、空気を通って届いた太陽の光
            const float3 skyLight = Atmosphere(float3(0.0f, 1.0f, 0.0f), sunDir) * 4.0f;
            const float3 sunLight = exp(-(kBetaRayleigh + kBetaOzone) * kRayleighHeight / max(sunDir.y + 0.15f, 0.05f))
                * saturate(sunDir.y) * gSky.sunIntensity * 0.05f;
            color = lerp(color, SrgbToLinear(gSky.groundColor) * (skyLight + sunLight), saturate(-dir.y * 3.0f));
        }
        // 太陽の円盤（地平線より上にあるときだけ）
        if (drawSunDisk && sunDir.y > -0.05f)
        {
            color += gSky.sunColor * smoothstep(gSky.sunCosRadius - 0.0004f, gSky.sunCosRadius, cosToSun) * gSky.sunIntensity * 0.5f;
        }
        // 明るさは丸めない（線形の HDR のまま。丸めるのは最後のトーンマップ）
        color *= gSky.exposure;
    }
    else
    {
        // 上は天頂の色へ、下は地面の色へ。地平線のあたりで混ぜる（色は sRGB で書いてあるので線形に直してから）
        const float3 zenith = SrgbToLinear(gSky.zenithColor);
        const float3 horizon = SrgbToLinear(gSky.horizonColor);
        const float3 ground = SrgbToLinear(gSky.groundColor);
        if (dir.y >= 0.0f) { color = lerp(horizon, zenith, pow(saturate(dir.y), 0.5f)); }
        else { color = lerp(horizon, ground, pow(saturate(-dir.y * 4.0f), 0.5f)); }
        // 太陽のまわりの明るさと円盤（円盤は 1 を超えるので、ブルームでにじむ）
        const float3 sun = SrgbToLinear(gSky.sunColor);
        color += sun * pow(saturate(cosToSun), 64.0f) * 0.4f;
        if (drawSunDisk) { color += sun * smoothstep(gSky.sunCosRadius - 0.0004f, gSky.sunCosRadius, cosToSun) * 8.0f; }
    }

    const float4 clouds = Clouds(dir, sunDir);
    color = lerp(color, clouds.rgb, clouds.a);

    PixelShaderOutput output;
    output.color = float4(color, 1.0f);
    return output;
}
