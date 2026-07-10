#include "include/color.slangh"

struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 worldNormal : NORMAL;
};

[[vk::binding(0, 0)]]
Texture2D gAlbedoMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gAlbedoSampler;

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 baseColor;
    float roughnessFactor;
    float metallicFactor;
    int useAlbedoTexture;
    float4 gAlbedoMapUvTransform;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 normal = normalize(input.worldNormal);
    float3 lightDirection = normalize(float3(0.5, 1.0, 0.7));
    float3 viewDirection = normalize(float3(0.0, 0.35, 1.0));
    float3 halfVector = normalize(lightDirection + viewDirection);

    float roughness = clamp(roughnessFactor, 0.04, 1.0);
    float metallic = clamp(metallicFactor, 0.0, 1.0);
    float4 albedo = baseColor;
    if (useAlbedoTexture != 0) {
        float2 albedoUv = input.texcoord * gAlbedoMapUvTransform.zw +
            gAlbedoMapUvTransform.xy;
        albedo *= gAlbedoMap.Sample(gAlbedoSampler, albedoUv);
    }
    float diffuse = max(dot(normal, lightDirection), 0.0);
    float specularPower = lerp(96.0, 8.0, roughness);
    float specular = pow(max(dot(normal, halfVector), 0.0), specularPower);
    float3 color = albedo.rgb * input.color;
    float3 diffuseColor = color * (0.25 + 0.75 * diffuse) * (1.0 - metallic * 0.35);
    float3 specularColor = lerp(float3(0.04, 0.04, 0.04), color, metallic) *
        specular * (1.0 - roughness * 0.65);
    return float4(
        LeisureClampColor(diffuseColor + specularColor), albedo.a);
}
