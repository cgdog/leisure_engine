// Vertex shader for Blinn-Phong lit primitives
// Outputs world-space position and normal for lighting calculation

struct VSInput {
    float3 position : POSITION;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 normal : NORMAL;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_pos : TEXCOORD1;
    float3 world_normal : NORMAL;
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

    // Transform normal to world space (assuming uniform scale)
    output.world_normal = normalize(mul((float3x3)modelMatrix, input.normal));
    output.world_pos = worldPos.xyz;

    return output;
}
