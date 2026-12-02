cbuffer SsaoCB : register(b0)
{
    float4 viewRight;
    float4 viewUp;
    float4 viewFwd;
    float4 projp;      // x=proj11 y=proj22 z=radius w=bias
    float4 screen;     // x=w y=h
    float4 kernel[16];
};

Texture2D<float4> g_in : register(t0);
SamplerState g_pt : register(s0);

struct VOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };

VOut VSFull(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VOut o;
    o.uv  = t;
    o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

float3 ViewPos(float2 uv, float z)
{
    float2 ndc = float2(uv.x * 2 - 1, 1 - uv.y * 2);
    return float3(ndc.x * z / projp.x, ndc.y * z / projp.y, z);
}

static const float bayer[16] = { 0, 8, 2, 10,  12, 4, 14, 6,  3, 11, 1, 9,  15, 7, 13, 5 };

float PSSsao(VOut i) : SV_TARGET
{
    int2 px = int2(i.pos.xy);
    float4 g = g_in.Load(int3(px, 0));
    float z = g.w;
    if (z > 500.0f) return 1.0f;                      // небо

    float3 Nw = g.xyz;
    float3 N = normalize(float3(dot(Nw, viewRight.xyz), dot(Nw, viewUp.xyz), dot(Nw, viewFwd.xyz)));
    float3 P = ViewPos(i.uv, z);

    float ang = bayer[(px.y & 3) * 4 + (px.x & 3)] / 16.0f * 6.2831853f;
    float3 rvec = float3(cos(ang), sin(ang), 0);
    float3 T = normalize(rvec - N * dot(rvec, N));
    float3 B = cross(N, T);

    float radius = projp.z, bias = projp.w;
    float occ = 0;
    [unroll] for (int k = 0; k < 16; ++k)
    {
        float3 s3 = kernel[k].xyz;
        float3 S = P + (T * s3.x + B * s3.y + N * s3.z) * radius;

        float2 uv = float2(S.x * projp.x / S.z * 0.5f + 0.5f,
                           0.5f - S.y * projp.y / S.z * 0.5f);
        float sceneZ = g_in.SampleLevel(g_pt, uv, 0).w;

        float range = smoothstep(0.0f, 1.0f, radius / max(abs(P.z - sceneZ), 1e-4f));
        occ += (sceneZ <= S.z - bias ? 1.0f : 0.0f) * range;
    }
    return 1.0f - occ / 16.0f;
}

float PSSsaoBlur(VOut i) : SV_TARGET
{
    int2 px = int2(i.pos.xy);
    int2 mx = int2(screen.xy) - 1;
    float sum = 0;
    [unroll] for (int y = -2; y <= 1; ++y)
        [unroll] for (int x = -2; x <= 1; ++x)
            sum += g_in.Load(int3(clamp(px + int2(x, y), 0, mx), 0)).r;
    return sum / 16.0f;
}