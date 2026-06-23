// PBR vertex shader
// Outputs world-space position, normal, tangent for PBR lighting

struct VSInput {
    float3 position : POSITION;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_pos : TEXCOORD1;
    float3 world_normal : NORMAL;
    float3 world_tangent : TANGENT;
    float3 world_bitangent : BITANGENT;
};

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;

    float4 worldPos = mul(modelMatrix, float4(input.position, 1.0));

    output.position = mul(viewProjMatrix, worldPos);
    output.color = input.color;
    output.texcoord = input.texcoord;

    // Transform normal to world space
    output.world_normal = normalize(mul((float3x3)modelMatrix, input.normal));

    // Transform tangent and compute bitangent
    output.world_tangent = normalize(mul((float3x3)modelMatrix, input.tangent.xyz));
    output.world_bitangent = cross(output.world_normal, output.world_tangent) * input.tangent.w;

    output.world_pos = worldPos.xyz;

    return output;
}
