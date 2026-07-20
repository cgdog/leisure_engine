// Opt-in screen-space scene-color refraction variant.
// Default pbr.frag.slang stays free of this extra framebuffer sampling path.

struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_pos : TEXCOORD1;
    float3 world_normal : TEXCOORD2;
    float3 world_tangent : TEXCOORD3;
    float tangent_w : TEXCOORD4;
};

[[vk::binding(5, 0)]] SamplerCube gIrradianceMap : register(t5) : register(s5);

[[vk::binding(6, 0)]] SamplerCube gPrefilteredMap : register(t6) : register(s6);

[[vk::binding(7, 0)]] Sampler2D gBRDFLUT : register(t7) : register(s7);

#if LE_SHADER_TARGET_D3D12
Texture2D gSceneColor : register(t9);
SamplerState gSceneColorSampler : register(s9);
#else
[[vk::binding(9, 0)]] Sampler2D gSceneColor : register(t9) : register(s9);
#endif

[[vk::push_constant]]
cbuffer PBRRefractionConstants {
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
    float4 refractionTintStrength;
    float4 refractionParams;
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

float3 PBRDirectionalLight(
    float3 N, float3 V, float3 L, float3 radiance,
    float3 albedo, float metallic, float roughness, float3 F0,
    float diffuseScale) {
    float3 H = normalize(V + L);
    float NDF = DistributionGGX(N, H, roughness);
    float geometry = GeometrySmith(N, V, L, roughness);
    float3 fresnel = FresnelSchlick(max(dot(H, V), 0.0), F0);
    float3 specular = NDF * geometry * fresnel /
        max(4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0), 0.0001);
    float3 diffuseWeight =
        (float3(1.0) - fresnel) * (1.0 - metallic) * diffuseScale;
    return (diffuseWeight * albedo / PI + specular) * radiance *
        max(dot(N, L), 0.0);
}

float3 IBLAmbient(float3 N, float3 V, float3 albedo,
                  float metallic, float roughness, float3 F0,
                  float diffuseScale) {
    float3 fresnel = FresnelSchlickRoughness(
        max(dot(N, V), 0.0), F0, roughness);
    float3 diffuseWeight =
        (float3(1.0) - fresnel) * (1.0 - metallic) * diffuseScale;
    float3 irradiance = gIrradianceMap.Sample(N).rgb;
    float3 reflected = reflect(-V, N);
    float3 prefiltered = gPrefilteredMap.SampleLevel(reflected, roughness * MAX_REFLECTION_LOD).rgb;
    float2 brdf = gBRDFLUT.Sample(float2(max(dot(N, V), 0.0), roughness)).rg;
    return (diffuseWeight * irradiance * albedo +
            prefiltered * (fresnel * brdf.x + brdf.y)) * iblIntensity;
}

float Max3(float3 value) {
    return max(max(value.x, value.y), value.z);
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 N = normalize(input.world_normal);
    float3 V = normalize(cameraPos - input.world_pos);
    float3 L = normalize(lightDir);

    float3 albedo = saturate(baseColorFactor.rgb * input.color);
    float metallic = saturate(metallicFactor);
    float roughness = clamp(roughnessFactor, 0.02, 1.0);
    float transmission = saturate(refractionTintStrength.a);
    float diffuseScale = 1.0 - transmission;
    float3 F0 = lerp(float3(0.04), albedo, metallic);

    float3 direct = PBRDirectionalLight(
        N, V, L, lightColor * lightIntensity, albedo, metallic, roughness,
        F0, diffuseScale);
    float3 ambient = useIBL != 0 ?
        IBLAmbient(N, V, albedo, metallic, roughness, F0, diffuseScale) :
        ambientColor * albedo * diffuseScale;
    float3 surface = ambient + direct;

    float ior = max(refractionParams.x, 1.0001);
    float3 refractedDirection = refract(-V, N, 1.0 / ior);
    if (dot(refractedDirection, refractedDirection) < 0.0001) {
        refractedDirection = reflect(-V, N);
    }

    float refractionLod = clamp(
        roughness * MAX_REFLECTION_LOD + refractionParams.w,
        0.0, MAX_REFLECTION_LOD);

    float thickness = max(refractionParams.y, 0.0);
    uint sceneWidth;
    uint sceneHeight;
    gSceneColor.GetDimensions(sceneWidth, sceneHeight);
    float2 refractedUv = input.position.xy /
        max(float2(sceneWidth, sceneHeight), float2(1.0));
    // Project a point reached by following the world-space refracted ray.
    // Using refractedDirection.xy directly as a UV offset mixes world and
    // screen coordinate spaces, making a rotating mesh produce periodic
    // folds even when its shape and smooth normals are rotationally
    // symmetric.
    float rayLength = max(thickness, 0.02);
    float4 surfaceClip = mul(
        viewProjMatrix, float4(input.world_pos, 1.0));
    float4 refractedClip = mul(
        viewProjMatrix,
        float4(input.world_pos + refractedDirection * rayLength, 1.0));
    float2 surfaceNdc = surfaceClip.xy /
        max(abs(surfaceClip.w), 0.0001);
    float2 refractedNdc = refractedClip.xy /
        max(abs(refractedClip.w), 0.0001);
    float2 screenUvDelta =
        (refractedNdc - surfaceNdc) * float2(0.5, -0.5);
    refractedUv += screenUvDelta;
    refractedUv = clamp(refractedUv, float2(0.001), float2(0.999));
#if LE_SHADER_TARGET_D3D12
    float3 refractedColor = gSceneColor.SampleLevel(
        gSceneColorSampler, refractedUv, refractionLod).rgb;
#else
    float3 refractedColor =
        gSceneColor.SampleLevel(refractedUv, refractionLod).rgb;
#endif

    float attenuationDistance = max(refractionParams.z, 0.001);
    float3 tint = saturate(refractionTintStrength.rgb);
    float3 absorption = max(float3(1.0) - tint, float3(0.0));
    float3 transmittance =
        exp(-absorption * thickness / attenuationDistance);
    refractedColor *= transmittance * lerp(float3(1.0), albedo, 0.16);

    float viewCosine = saturate(abs(dot(N, V)));
    float dielectricFresnel =
        0.04 + 0.96 * pow(1.0 - viewCosine, 5.0);
    float transmissionWeight =
        transmission * (1.0 - dielectricFresnel);
    float3 mappedSurface = max(surface, float3(0.0));
    mappedSurface = mappedSurface / (mappedSurface + float3(1.0));
    float3 color = lerp(mappedSurface, refractedColor,
                        transmissionWeight);
    return float4(color, 1.0);
}
