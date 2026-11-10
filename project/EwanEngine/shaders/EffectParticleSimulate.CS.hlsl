#include "EffectParticle.hlsli"

// 生きている粒を動かす。進める秒は時間の流れごと（gStep.seconds）で、ヒットストップなら 0。
// 動かし方は CPU の EffectInstance::Advance と同じ順（経過 → 力 → 場所）に、JSON の forces を足した物

StructuredBuffer<NodeParams> gParams : register(t1);
StructuredBuffer<float4> gCurves : register(t2);

RWStructuredBuffer<Particle> gParticles : register(u0);
RWStructuredBuffer<uint> gDead : register(u1);
RWStructuredBuffer<uint> gAlive : register(u2);
RWStructuredBuffer<uint> gAliveNext : register(u3);
RWByteAddressBuffer gCounters : register(u4);

static const float kPi = 3.14159265f;

// カールノイズの元（なめらかな場）。これの回転（curl）を取ると、湧き出しの無い渦の流れになる
float3 Potential(float3 p)
{
    return float3(
        sin(p.y * 1.3f + sin(p.z * 0.7f)) + 0.5f * sin(p.z * 2.3f + 1.7f),
        sin(p.z * 1.1f + sin(p.x * 0.9f)) + 0.5f * sin(p.x * 2.1f + 0.3f),
        sin(p.x * 1.2f + sin(p.y * 0.8f)) + 0.5f * sin(p.y * 2.7f + 2.9f));
}

float3 Curl(float3 p)
{
    const float e = 0.05f;
    float3 dx = (Potential(p + float3(e, 0.0f, 0.0f)) - Potential(p - float3(e, 0.0f, 0.0f))) / (2.0f * e);
    float3 dy = (Potential(p + float3(0.0f, e, 0.0f)) - Potential(p - float3(0.0f, e, 0.0f))) / (2.0f * e);
    float3 dz = (Potential(p + float3(0.0f, 0.0f, e)) - Potential(p - float3(0.0f, 0.0f, e))) / (2.0f * e);
    return float3(dy.z - dz.y, dz.x - dx.z, dx.y - dy.x);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gCounters.Load(kCounterAlive)) { return; }
    uint index = gAlive[id.x];
    Particle p = gParticles[index];
    NodeParams node = gParams[p.slot];
    float seconds = gStep.seconds[node.clock];

    bool alive = true;
    if (seconds > 0.0f)
    {
        p.age += seconds * 60.0f;
        alive = p.age < p.life;
        if (alive)
        {
            float t = saturate(p.age / p.life);

            // 力（m/秒²）。速度に積む。風と渦の向きはエフェクトの向き（出た時の親の向きで回す）、重力・床・カールノイズはワールド
            float3 force = p.force;
            force += node.gravity * seconds;
            if (node.drag > 0.0f)
            {
                force -= force * saturate(node.drag * seconds);
            }
            if (node.windStrength > 0.0f)
            {
                force += (RotateByQuaternion(p.frameRotation, node.windVelocity) - force) * saturate(node.windStrength * seconds);
            }
            if (node.vortexStrength != 0.0f || node.vortexPull != 0.0f)
            {
                float3 axis = RotateByQuaternion(p.frameRotation, node.vortexAxis);
                float3 fromCenter = p.position - (p.origin + RotateByQuaternion(p.frameRotation, node.vortexCenter));
                fromCenter -= axis * dot(fromCenter, axis);
                float distance = length(fromCenter);
                if (distance > 1e-4f)
                {
                    float3 outward = fromCenter / distance;
                    force += (cross(axis, outward) * node.vortexStrength - outward * node.vortexPull) * seconds;
                }
            }
            if (node.curlStrength != 0.0f)
            {
                float3 q = p.position * node.curlScale + float3(0.0f, gStep.times[node.clock] * node.curlSpeed, 0.0f);
                force += Curl(q) * node.curlStrength * seconds;
            }

            float speed = EvaluateValue(node.speed, t, p.seed, node.curveBase, gCurves).x;
            float3 velocity = RotateByQuaternion(p.frameRotation, EvaluateValue(node.velocity, t, p.seed, node.curveBase, gCurves).xyz);
            float3 motion = p.direction * speed + velocity;
            float3 total = motion + force;
            p.position += total * seconds;

            // 床。ゲームの当たり判定とは関係ない（見た目だけ）
            if (node.floorMode != kFloorNone && p.position.y < node.floorHeight)
            {
                if (node.floorMode == kFloorKill)
                {
                    alive = false;
                }
                else if (total.y < 0.0f)
                {
                    p.position.y = node.floorHeight;
                    // 跳ね返った速度になるように、力の分を直す（向きと速さの分はそのまま足されるので引いておく）
                    force.y = -total.y * node.floorBounce - motion.y;
                    force.xz -= total.xz * saturate(node.floorFriction);
                    total = motion + force;
                }
            }
            p.force = force;
            p.worldVelocity = total;

            float4 color = EvaluateValue(node.color, t, p.seed, node.curveBase, gCurves);
            float intensity = EvaluateValue(node.intensity, t, p.seed, node.curveBase, gCurves).x;
            p.size = EvaluateValue(node.size, t, p.seed, node.curveBase, gCurves).x;
            p.color = float4(ToLinear(color.r) * intensity, ToLinear(color.g) * intensity, ToLinear(color.b) * intensity, saturate(color.a));
            p.rotation = EvaluateValue(node.rotation, t, p.seed, node.curveBase, gCurves).x * (kPi / 180.0f);
            p.dissolve = saturate(EvaluateValue(node.dissolve, t, p.seed, node.curveBase, gCurves).x);
        }
        gParticles[index] = p;
    }

    if (alive)
    {
        uint position;
        gCounters.InterlockedAdd(kCounterAliveNext, 1u, position);
        gAliveNext[position] = index;
    }
    else
    {
        uint position;
        gCounters.InterlockedAdd(kCounterDead, 1u, position);
        gDead[position] = index;
    }
}
