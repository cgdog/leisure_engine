struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_pos : TEXCOORD1;
    float3 world_normal : NORMAL;
    float3 world_tangent : TANGENT;
    float3 world_bitangent : BITANGENT;
};

[[vk::push_constant]]
cbuffer GBufferMaterial {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 baseColorFactor;
    float metallicFactor;
    float roughnessFactor;
    float occlusionStrength;
    float emissiveStrength;
};

struct GBufferOutput {
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 material : SV_Target2;
};

[shader("fragment")]
GBufferOutput main(PSInput input) {
    GBufferOutput output;
    output.albedo = float4(baseColorFactor.rgb * input.color,
                           baseColorFactor.a);
    output.normal = float4(normalize(input.world_normal) * 0.5 + 0.5,
                           clamp(roughnessFactor, 0.04, 1.0));
    output.material = float4(
        saturate(metallicFactor),
        saturate(occlusionStrength),
        max(emissiveStrength, 0.0),
        0.0);
    return output;
}
