// PBR fragment shader with directional light, point lights, and IBL
// Uses metallic-roughness workflow

struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_pos : TEXCOORD1;
    float3 world_normal : TEXCOORD2;
    float3 world_tangent : TEXCOORD3;
    float tangent_w : TEXCOORD4;
};

// PBR textures
[[vk::binding(0, 0)]]
Texture2D gAlbedoMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gAlbedoSampler;

[[vk::binding(1, 0)]]
Texture2D gNormalMap : register(t1);
[[vk::binding(1, 0)]]
SamplerState gNormalSampler;

[[vk::binding(2, 0)]]
Texture2D gMetallicRoughnessMap : register(t2);
[[vk::binding(2, 0)]]
SamplerState gMetallicRoughnessSampler;

[[vk::binding(3, 0)]]
Texture2D gOcclusionMap : register(t3);
[[vk::binding(3, 0)]]
SamplerState gOcclusionSampler;

[[vk::binding(4, 0)]]
Texture2D gEmissiveMap : register(t4);
[[vk::binding(4, 0)]]
SamplerState gEmissiveSampler;

// IBL textures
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

// Material and lighting parameters as push constants
[[vk::push_constant]]
cbuffer PBRConstants {
    float4x4 modelMatrix;           // offset 0
    float4x4 viewProjMatrix;        // offset 64

    // Directional light
    float3 lightDir;                // offset 128
    float padding1;
    float3 lightColor;              // offset 144
    float lightIntensity;           // offset 156

    // Ambient / IBL
    float3 ambientColor;            // offset 160
    float padding3;
    float3 cameraPos;               // offset 176
    float padding4;

    // Material overrides (used when no texture is bound)
    float4 baseColorFactor;         // offset 192
    float metallicFactor;           // offset 208
    float roughnessFactor;          // offset 212
    float occlusionStrength;        // offset 216
    float emissiveStrength;         // offset 220
    float iblIntensity;             // offset 224
    int useAlbedoTexture;           // offset 228
    int useNormalTexture;           // offset 232
    int useMetallicRoughnessTexture;// offset 236
    int useOcclusionTexture;        // offset 240
    int useEmissiveTexture;         // offset 244
    int useIBL;                     // offset 248
    int alphaPacked;                // offset 252: mode bits 0..1, cutoff 8..23
};

// Constants
static const float PI = 3.14159265359;

// ========== PBR Functions ==========

// Fresnel-Schlick approximation
float3 FresnelSchlick(float cosTheta, float3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// Fresnel-Schlick with roughness (for IBL)
float3 FresnelSchlickRoughness(float cosTheta, float3 F0, float roughness) {
    return F0 + (max(float3(1.0 - roughness, 1.0 - roughness, 1.0 - roughness), F0) - F0)
        * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// GGX/Trowbridge-Reitz distribution
float DistributionGGX(float3 N, float3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;

    float nom = a2;
    float denom = (NdotH2 * (a2 - 1.0) + 1.0);
    denom = PI * denom * denom;

    return nom / denom;
}

// Geometry Schlick-GGX
float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    float nom = NdotV;
    float denom = NdotV * (1.0 - k) + k;
    return nom / denom;
}

// Geometry Smith
float GeometrySmith(float3 N, float3 V, float3 L, float roughness) {
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    float ggx2 = GeometrySchlickGGX(NdotV, roughness);
    float ggx1 = GeometrySchlickGGX(NdotL, roughness);
    return ggx1 * ggx2;
}

// Perturb normal from normal map (tangent space -> world space)
float3 PerturbNormal(float3 N, float3 T, float tangent_w, float3 texNormal) {
    // Unpack from [0,1] to [-1,1]
    texNormal = normalize(texNormal * 2.0 - 1.0);

    // Re-orthogonalize TBN after interpolation
    N = normalize(N);
    T = normalize(T - N * dot(N, T));
    float3 B = normalize(cross(N, T)) * tangent_w;

    return normalize(T * texNormal.x + B * texNormal.y + N * texNormal.z);
}

// PBR direct lighting
float3 PBRDirectionalLight(
    float3 N, float3 V, float3 L,
    float3 lightColor, float3 albedo,
    float metallic, float roughness, float3 F0) {

    float3 H = normalize(V + L);

    // Radiance
    float3 radiance = lightColor;

    // Cook-Torrance BRDF
    float NDF = DistributionGGX(N, H, roughness);
    float G = GeometrySmith(N, V, L, roughness);
    float3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);

    float3 numerator = NDF * G * F;
    float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001;
    float3 specular = numerator / denominator;

    // kS = Fresnel (specular), kD = diffuse
    float3 kS = F;
    float3 kD = (float3(1.0, 1.0, 1.0) - kS) * (1.0 - metallic);

    float NdotL = max(dot(N, L), 0.0);
    return (kD * albedo / PI + specular) * radiance * NdotL;
}

// IBL ambient lighting using split-sum approximation
float3 IBLAmbient(
    float3 N, float3 V,
    float3 albedo, float metallic, float roughness,
    float3 F0, float ao, float ibl_intensity) {

    float3 kS = FresnelSchlickRoughness(max(dot(N, V), 0.0), F0, roughness);
    float3 kD = (float3(1.0, 1.0, 1.0) - kS) * (1.0 - metallic);

    // Diffuse IBL: sample irradiance map
    float3 irradiance = gIrradianceMap.Sample(gIrradianceSampler, N).rgb;

    // Specular IBL: sample prefiltered environment map and BRDF LUT
    float3 R = reflect(-V, N);
    const float MAX_REFLECTION_LOD = 4.0;  // number of mip levels in prefiltered map minus 1
    float3 prefilteredColor = gPrefilteredMap.SampleLevel(gPrefilteredSampler, R, roughness * MAX_REFLECTION_LOD).rgb;
    float2 brdf = gBRDFLUT.Sample(gBRDFLUTSampler, float2(max(dot(N, V), 0.0), roughness)).rg;
    float3 specular = prefilteredColor * (kS * brdf.x + brdf.y);

    float3 ambient = (kD * irradiance * albedo + specular) * ao * ibl_intensity;
    return ambient;
}

// Simple ambient fallback when IBL is not available
float3 SimpleAmbient(float3 albedo, float3 ambientColor, float ao) {
    return albedo * ambientColor * ao;
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    const uint alphaState = uint(alphaPacked);
    const int alphaMode = int(alphaState & 0x3u);
    const float alphaCutoff =
        float((alphaState >> 8u) & 0xffffu) / 65535.0;
    // Sample base color / albedo
    float4 albedo;
    if (useAlbedoTexture != 0) {
        albedo = gAlbedoMap.Sample(gAlbedoSampler, input.texcoord);
        albedo *= baseColorFactor;
    } else {
        albedo = baseColorFactor;
    }
    albedo.rgb *= input.color;
    if (alphaMode == 1 && albedo.a < alphaCutoff) {
        discard;
    }

    // Sample metallic-roughness
    float metallic = metallicFactor;
    float roughness = roughnessFactor;
    if (useMetallicRoughnessTexture != 0) {
        float3 mr = gMetallicRoughnessMap.Sample(gMetallicRoughnessSampler, input.texcoord).rgb;
        metallic = mr.b * metallicFactor;   // Blue channel = metallic
        roughness = mr.g * roughnessFactor; // Green channel = roughness
    }
    roughness = clamp(roughness, 0.04, 1.0);

    // Sample normal map
    float3 N = normalize(input.world_normal);
    if (useNormalTexture != 0) {
        float3 texNormal = gNormalMap.Sample(gNormalSampler, input.texcoord).rgb;
        N = PerturbNormal(input.world_normal, input.world_tangent, input.tangent_w, texNormal);
    }

    // Sample occlusion
    float ao = 1.0;
    if (useOcclusionTexture != 0) {
        ao = gOcclusionMap.Sample(gOcclusionSampler, input.texcoord).r;
        ao = 1.0 + (ao - 1.0) * occlusionStrength; // Lerp towards 1.0
    }

    // Sample emissive
    float3 emissive = float3(0.0, 0.0, 0.0);
    if (useEmissiveTexture != 0) {
        emissive = gEmissiveMap.Sample(gEmissiveSampler, input.texcoord).rgb * emissiveStrength;
    }

    // View direction
    float3 V = normalize(cameraPos - input.world_pos);

    // F0: surface reflection at zero incidence
    // Dielectrics have F0 around 0.04, metals use albedo as F0
    float3 F0 = float3(0.04, 0.04, 0.04);
    F0 = lerp(F0, albedo.rgb, metallic);

    // ========== Lighting ==========
    float3 Lo = float3(0.0, 0.0, 0.0);

    // Directional light
    float3 L = normalize(lightDir);
    Lo += PBRDirectionalLight(N, V, L, lightColor * lightIntensity,
                              albedo.rgb, metallic, roughness, F0);

    // Ambient / IBL
    float3 ambient;
    if (useIBL != 0) {
        ambient = IBLAmbient(N, V, albedo.rgb, metallic, roughness, F0, ao, iblIntensity);
    } else {
        ambient = SimpleAmbient(albedo.rgb, ambientColor, ao);
    }

    float3 color = ambient + Lo + emissive;

    // Simple tone mapping (Reinhard)
    color = color / (color + float3(1.0, 1.0, 1.0));

    // Keep output linear; the sRGB swapchain attachment performs final encoding.
    return float4(color, alphaMode == 2 ? albedo.a : 1.0);
}
