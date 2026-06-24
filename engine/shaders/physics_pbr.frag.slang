struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_pos : TEXCOORD1;
    float3 world_normal : NORMAL;
    float3 world_tangent : TANGENT;
    float3 world_bitangent : BITANGENT;
};

[[vk::binding(5, 0)]]
TextureCube gIrradianceMap;
[[vk::binding(5, 0)]]
SamplerState gIrradianceSampler;

[[vk::binding(6, 0)]]
TextureCube gPrefilteredMap;
[[vk::binding(6, 0)]]
SamplerState gPrefilteredSampler;

[[vk::binding(7, 0)]]
Texture2D gBRDFLUT;
[[vk::binding(7, 0)]]
SamplerState gBRDFLUTSampler;

[[vk::binding(9, 0)]]
Texture2DArray<float> gShadowMap;
[[vk::binding(9, 0)]]
SamplerState gShadowSampler;

struct ShadowData {
    float4x4 lightViewProj[4];
    float4x4 viewMatrix;
    float4 cascadeSplits;
    float4 shadowParams;
    int4 shadowOptions;
};

[[vk::binding(10, 0)]]
ConstantBuffer<ShadowData> gShadowData;

[[vk::push_constant]]
cbuffer PBRConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float3 lightDir;
    float padding1;
    float3 lightColor;
    float lightIntensity;
    float3 ambientColor;
    float padding3;
    float3 cameraPos;
    float padding4;
    float4 baseColorFactor;
    float metallicFactor;
    float roughnessFactor;
    float occlusionStrength;
    float emissiveStrength;
    float iblIntensity;
    int useAlbedoTexture;
    int useNormalTexture;
    int useMetallicRoughnessTexture;
    int useOcclusionTexture;
    int useEmissiveTexture;
    int useIBL;
    float2 paddingEnd;
};

static const float PI = 3.14159265359;

float3 FresnelSchlick(float cosTheta, float3 F0) {
    return F0 + (1.0 - F0) *
        pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float3 FresnelSchlickRoughness(
    float cosTheta, float3 F0, float roughness) {
    return F0 +
        (max(float3(1.0 - roughness), F0) - F0) *
        pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float DistributionGGX(float3 N, float3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denominator = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * denominator * denominator, 0.0001);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = r * r / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 0.0001);
}

float GeometrySmith(float3 N, float3 V, float3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
        GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

int SelectCascade(float viewDepth) {
    int cascade = max(gShadowData.shadowOptions.x - 1, 0);
    for (int i = 0; i < gShadowData.shadowOptions.x; ++i) {
        if (viewDepth <= gShadowData.cascadeSplits[i]) {
            cascade = i;
            break;
        }
    }
    return cascade;
}

float SampleShadow(float3 worldPosition, float3 normal) {
    if (gShadowData.shadowParams.w < 0.5) {
        return 0.0;
    }

    float viewDepth = abs(mul(
        gShadowData.viewMatrix, float4(worldPosition, 1.0)).z);
    int cascade = SelectCascade(viewDepth);
    float4 lightClip = mul(
        gShadowData.lightViewProj[cascade],
        float4(worldPosition, 1.0));
    float3 ndc = lightClip.xyz / lightClip.w;
    float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    if (ndc.z < 0.0 || ndc.z > 1.0 ||
        any(uv < float2(0.0)) || any(uv > float2(1.0))) {
        return 0.0;
    }

    float3 N = normalize(normal);
    float3 L = normalize(lightDir);
    float bias = max(
        gShadowData.shadowParams.x,
        gShadowData.shadowParams.y *
            (1.0 - max(dot(N, L), 0.0)));
    float texel = 1.0 / max(gShadowData.shadowParams.z, 1.0);
    float shadow = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float depth = gShadowMap.SampleLevel(
                gShadowSampler,
                float3(uv + float2(x, y) * texel, float(cascade)),
                0.0);
            shadow += ndc.z - bias > depth ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 albedo = baseColorFactor.rgb * input.color;
    float metallic = clamp(metallicFactor, 0.0, 1.0);
    float roughness = clamp(roughnessFactor, 0.04, 1.0);
    float3 N = normalize(input.world_normal);
    float3 V = normalize(cameraPos - input.world_pos);
    float3 L = normalize(lightDir);
    float3 H = normalize(V + L);
    float3 F0 = lerp(float3(0.04), albedo, metallic);

    float NDF = DistributionGGX(N, H, roughness);
    float geometry = GeometrySmith(N, V, L, roughness);
    float3 fresnel = FresnelSchlick(max(dot(H, V), 0.0), F0);
    float denominator =
        4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) +
        0.0001;
    float3 specular = NDF * geometry * fresnel / denominator;
    float3 diffuseWeight =
        (float3(1.0) - fresnel) * (1.0 - metallic);
    float3 direct =
        (diffuseWeight * albedo / PI + specular) *
        lightColor * lightIntensity * max(dot(N, L), 0.0);
    direct *= 1.0 - SampleShadow(input.world_pos, N);

    float3 ambient;
    if (useIBL != 0) {
        float3 ambientFresnel = FresnelSchlickRoughness(
            max(dot(N, V), 0.0), F0, roughness);
        float3 ambientDiffuseWeight =
            (float3(1.0) - ambientFresnel) * (1.0 - metallic);
        float3 irradiance =
            gIrradianceMap.Sample(gIrradianceSampler, N).rgb;
        float3 reflected = reflect(-V, N);
        float3 prefiltered = gPrefilteredMap.SampleLevel(
            gPrefilteredSampler, reflected, roughness * 4.0).rgb;
        float2 brdf = gBRDFLUT.Sample(
            gBRDFLUTSampler,
            float2(max(dot(N, V), 0.0), roughness)).rg;
        ambient =
            (ambientDiffuseWeight * irradiance * albedo +
             prefiltered *
                (ambientFresnel * brdf.x + brdf.y)) *
            iblIntensity;
    } else {
        ambient = ambientColor * albedo;
    }

    float3 color = ambient + direct;
    color = color / (color + float3(1.0));
    return float4(color, baseColorFactor.a);
}
