cbuffer Params : register(b0)
{
    float4x4 mvp;
    float4x4 world;
    float time;
    float pulse;
    float mode;
    float pad;
    float4 lightDir;
    float4 camPos;
    float4 material;       // x = metallic, y = roughness
};

struct Light
{
    float3 pos;   float range;
    float3 color; float intensity;
};

cbuffer LightCB : register(b1)
{
    float4 ambientColor;
    int    lightCount;
    float3 _lpad;
    Light  lights[8];
    float4x4 lightVP;
};

Texture2D              g_texture    : register(t0);
Texture2D<float>       g_shadow     : register(t1);
Texture2D              g_normal     : register(t2);
Texture2D              g_mr         : register(t3);
Texture2D<float>       g_ssao       : register(t4);
SamplerState           g_sampler    : register(s0);
SamplerComparisonState g_shadowSamp : register(s1);

static const float PI = 3.14159265f;

struct VSInput
{
    float3 position : POSITION;
    float4 color    : COLOR;
    float2 uv       : TEXCOORD0;
    float3 normal   : NORMAL;
    float4 tangent  : TANGENT;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float4 color    : COLOR;
    float2 uv       : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float3 worldPos : TEXCOORD2;
    float4 tangent  : TEXCOORD3;
};
float4 PSPrepass(PSInput i) : SV_TARGET
{
    return float4(normalize(i.normal), 1.0f / i.position.w);
}
PSInput VSMain(VSInput i)
{
    PSInput o;
    float scale = 1.0f + pulse * sin(time * 4.0f);
    float4 localPos = float4(i.position * scale, 1.0f);

    float4 wp = mul(localPos, world);
    o.position = mul(localPos, mvp);
    o.worldPos = wp.xyz;
    o.normal   = normalize(mul(i.normal, (float3x3)world));
    o.tangent  = float4(normalize(mul(i.tangent.xyz, (float3x3)world)), i.tangent.w);
    o.color = i.color;
    o.uv = i.uv;
    return o;
}

float4 VSShadow(VSInput i) : SV_POSITION
{
    float scale = 1.0f + pulse * sin(time * 4.0f);
    return mul(float4(i.position * scale, 1.0f), mvp);
}

// ---------------- небо ----------------
struct SkyVSOut
{
    float4 pos : SV_POSITION;
    float2 ndc : TEXCOORD0;
};

SkyVSOut VSSky(uint id : SV_VertexID)
{
    float2 uv = float2((id << 1) & 2, id & 2);
    SkyVSOut o;
    o.pos = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 1.0f, 1.0f);
    o.ndc = o.pos.xy;
    return o;
}

// цвет неба в Ћ»Ќ≈…Ќќћ пространстве по направлению
float3 SkyColor(float3 dir)
{
    float3 zenith  = float3(0.03f, 0.06f, 0.18f);
    float3 horizon = float3(0.55f, 0.38f, 0.42f);
    float3 ground  = float3(0.10f, 0.10f, 0.13f);

    float h = dir.y;
    float3 col = lerp(horizon, zenith, pow(saturate(h), 0.5f));
    col = lerp(col, ground, saturate(-h * 4.0f));

    float3 S = normalize(-lightDir.xyz);
    float sd = saturate(dot(dir, S));
    col += float3(1.0f, 0.85f, 0.6f) * (pow(sd, 400.0f) * 2.0f + pow(sd, 8.0f) * 0.25f);

    return pow(col, 2.2f);      // палитра подбиралась Ђна глазї, переводим в линейное
}

float4 PSSky(SkyVSOut i) : SV_TARGET
{
    float4 w = mul(float4(i.ndc, 1.0f, 1.0f), mvp);   // в mvp лежит обратна€ view*proj
    float3 dir = normalize(w.xyz / w.w - camPos.xyz);
    return float4(SkyColor(dir), 1.0f);
}

// ---------------- тень ----------------
float ShadowFactor(float3 worldPos)
{
    float4 lp = mul(float4(worldPos, 1.0f), lightVP);
    float3 p  = lp.xyz / lp.w;
    float2 uv = float2(p.x * 0.5f + 0.5f, -p.y * 0.5f + 0.5f);

    if (uv.x < 0 || uv.x > 1 || uv.y < 0 || uv.y > 1 || p.z > 1.0f)
        return 1.0f;

    const float texel = 1.0f / 2048.0f;
    float sum = 0.0f;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            sum += g_shadow.SampleCmpLevelZero(g_shadowSamp, uv + float2(x, y) * texel, p.z - 0.0015f);
    return sum / 9.0f;
}

// ---------------- PBR ----------------
float DistributionGGX(float NdotH, float a)
{
    float a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    return a2 / (PI * d * d + 1e-6f);
}

float GeometrySchlick(float NdotX, float k)
{
    return NdotX / (NdotX * (1.0f - k) + k);
}

float3 FresnelSchlick(float cosTheta, float3 F0)
{
    return F0 + (1.0f - F0) * pow(1.0f - saturate(cosTheta), 5.0f);
}

// L = направление Ќј свет, radiance = цвет * сила * затухание * тень
float3 PBR(float3 N, float3 V, float3 L, float3 radiance,
           float3 albedo, float metallic, float roughness)
{
    float3 H = normalize(V + L);
    float NdotL = saturate(dot(N, L));
    float NdotV = max(dot(N, V), 1e-4f);
    float NdotH = saturate(dot(N, H));
    float HdotV = saturate(dot(H, V));

    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);

    float D = DistributionGGX(NdotH, roughness * roughness);
    float k = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
    float G = GeometrySchlick(NdotV, k) * GeometrySchlick(NdotL, k);
    float3 F = FresnelSchlick(HdotV, F0);

    float3 specular = (D * G * F) / (4.0f * NdotV * NdotL + 1e-4f);
    float3 kD = (1.0f - F) * (1.0f - metallic);
    return (kD * albedo / PI + specular) * radiance * NdotL;
}

float4 PSMain(PSInput i) : SV_TARGET
{
    // ореолы и частицы: свет€тс€ сами, €ркость выше 1.0 пойдЄт в bloom
    if (mode > 0.5f)
    {
        float d = length(i.uv * 2.0f - 1.0f);
        float b = saturate(1.0f - d);
        b *= b;
        return float4(pow(i.color.rgb, 2.2f) * 3.0f, i.color.a * b);
    }

    // нормаль с нормал-маппингом
    float3 Ng = normalize(i.normal);
    float3 T  = normalize(i.tangent.xyz - Ng * dot(Ng, i.tangent.xyz));
    float3 Bt = cross(Ng, T) * i.tangent.w;
    float3 nt = g_normal.Sample(g_sampler, i.uv).xyz * 2.0f - 1.0f;
    float3 N  = normalize(T * nt.x + Bt * nt.y + Ng * nt.z);

    float3 V = normalize(camPos.xyz - i.worldPos);

    float3 albedo = pow(i.color.rgb, 2.2f) * g_texture.Sample(g_sampler, i.uv).rgb;

    float3 orm = g_mr.Sample(g_sampler, i.uv).rgb;
    float metallic  = saturate(material.x * orm.b);
    float roughness = clamp(material.y * orm.g, 0.04f, 1.0f);

    float ssao = g_ssao.Load(int3((int2)i.position.xy, 0)).r;
    float ao = orm.r * ssao;

    float3 Lo = 0;

    // солнце с тенью
    float shadow = ShadowFactor(i.worldPos + Ng * 0.03f);
    float3 sunL = normalize(-lightDir.xyz);
    float3 sunRadiance = float3(1.0f, 0.95f, 0.85f) * 3.0f * shadow;
    Lo += PBR(N, V, sunL, sunRadiance, albedo, metallic, roughness);

    // точечные лампы
    for (int k = 0; k < lightCount; ++k)
    {
        float3 Lv = lights[k].pos - i.worldPos;
        float dist = length(Lv);
        float3 L = Lv / max(dist, 1e-4f);

        float att = saturate(1.0f - dist / lights[k].range);
        att *= att;

        float3 radiance = lights[k].color * lights[k].intensity * att * PI;
        Lo += PBR(N, V, L, radiance, albedo, metallic, roughness);
    }

    // окружение: небо как фоновый свет и как отражение
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
    float3 F  = FresnelSchlick(max(dot(N, V), 0.0f), F0);

    float3 ambient = albedo * (ambientColor.rgb + SkyColor(N) * 0.3f) * (1.0f - metallic) * ao;
    float3 R = reflect(-V, N);
    float3 envSpec = SkyColor(R) * F * (1.0f - roughness * 0.8f) * ao ;

    float3 color = ambient + Lo + envSpec;
    return float4(color, 1.0f);          // линейный HDR: ACES и sRGB сделает проход tone mapping
}