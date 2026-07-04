// Opt-in PBR subsurface/thin-object scattering variant.
// Use this only for materials that need the extra backlighting work.

struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_pos : TEXCOORD1;
    float3 world_normal : TEXCOORD2;
    float3 world_tangent : TEXCOORD3;
    float tangent_w : TEXCOORD4;
};

[[vk::binding(5, 0)]]
TextureCube gIrradianceMap : register(t5);
[[vk::binding(5, 0)]]
SamplerState gIrradianceSampler;

[[vk::binding(6, 0)]]
TextureCube gPrefilteredMap : register(t6);
[[vk::binding(6, 0)]]
SamplerState gPrefilteredSampler;

[[vk::binding(7, 0)]]
Texture2D gBRDFLUT : register(t7);
[[vk::binding(7, 0)]]
SamplerState gBRDFLUTSampler;

[[vk::push_constant]]
cbuffer PBRScatteringConstants {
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
    float4 scatteringColorStrength;
    float4 scatteringParams;
    float metallicFactor;
    float roughnessFactor;
    float iblIntensity;
    int useIBL;
};

static const float PI = 3.14159265359;
static const float MAX_REFLECTION_LOD = 4.0;

float3 FresnelSchlick(float cosTheta, float3 F0) {
    return F0 + (1.0 - F0) *
        pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float3 FresnelSchlickRoughness(float cosTheta, float3 F0, float roughness) {
    return F0 +
        (max(float3(1.0 - roughness), F0) - F0) *
        pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float DistributionGGX(float3 N, float3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * denom * denom, 0.0001);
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

float3 PBRDirectionalLight(float3 N, float3 V, float3 L, float3 radiance,
                           float3 albedo, float metallic, float roughness,
                           float3 F0) {
    float3 H = normalize(V + L);
    float NDF = DistributionGGX(N, H, roughness);
    float geometry = GeometrySmith(N, V, L, roughness);
    float3 fresnel = FresnelSchlick(max(dot(H, V), 0.0), F0);
    float3 specular = NDF * geometry * fresnel /
        max(4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0), 0.0001);
    float3 diffuseWeight =
        (float3(1.0) - fresnel) * (1.0 - metallic);
    return (diffuseWeight * albedo / PI + specular) * radiance *
        max(dot(N, L), 0.0);
}

float3 IBLAmbient(float3 N, float3 V, float3 albedo,
                  float metallic, float roughness, float3 F0) {
    float3 fresnel = FresnelSchlickRoughness(
        max(dot(N, V), 0.0), F0, roughness);
    float3 diffuseWeight =
        (float3(1.0) - fresnel) * (1.0 - metallic);
    float3 irradiance = gIrradianceMap.Sample(gIrradianceSampler, N).rgb;
    float3 reflected = reflect(-V, N);
    float3 prefiltered = gPrefilteredMap.SampleLevel(
        gPrefilteredSampler, reflected, roughness * MAX_REFLECTION_LOD).rgb;
    float2 brdf = gBRDFLUT.Sample(
        gBRDFLUTSampler,
        float2(max(dot(N, V), 0.0), roughness)).rg;
    return (diffuseWeight * irradiance * albedo +
            prefiltered * (fresnel * brdf.x + brdf.y)) * iblIntensity;
}

float3 SubsurfaceScatter(float3 N, float3 V, float3 L,
                         float3 radiance, float3 albedo) {
    float strength = saturate(scatteringColorStrength.a);
    if (strength <= 0.0) {
        return float3(0.0);
    }

    float power = max(scatteringParams.x, 0.25);
    float distortion = scatteringParams.y;
    float wrap = saturate(scatteringParams.z);
    float thickness = saturate(scatteringParams.w);
    float3 scatterColor = saturate(scatteringColorStrength.rgb);

    float3 distortedLight = normalize(L + N * distortion);
    float forwardScatter = pow(
        saturate(dot(V, -distortedLight)), power);
    float wrappedNdotL = saturate((dot(N, L) + wrap) / (1.0 + wrap));
    float frontNdotL = saturate(dot(N, L));
    float rimScatter = max(wrappedNdotL - frontNdotL, 0.0);
    float scatterMask = strength * thickness *
        (forwardScatter + rimScatter * 0.7);

    return scatterColor * albedo * radiance * scatterMask;
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 N = normalize(input.world_normal);
    float3 V = normalize(cameraPos - input.world_pos);
    float3 L = normalize(lightDir);

    float3 albedo = saturate(baseColorFactor.rgb * input.color);
    float metallic = saturate(metallicFactor);
    float roughness = clamp(roughnessFactor, 0.04, 1.0);
    float3 F0 = lerp(float3(0.04), albedo, metallic);
    float3 radiance = lightColor * lightIntensity;

    float3 direct = PBRDirectionalLight(
        N, V, L, radiance, albedo, metallic, roughness, F0);
    float3 scatter = SubsurfaceScatter(N, V, L, radiance, albedo);
    float3 ambient = useIBL != 0 ?
        IBLAmbient(N, V, albedo, metallic, roughness, F0) :
        ambientColor * albedo;

    float3 color = ambient + direct + scatter;
    color = color / (color + float3(1.0));
    return float4(color, baseColorFactor.a);
}
