// PBR vertex shader
// Outputs world-space position, normal, tangent for PBR lighting

struct VSInput {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 color : COLOR;
    [[vk::location(2)]] float2 texcoord : TEXCOORD;
    [[vk::location(3)]] float3 normal : NORMAL;
    [[vk::location(4)]] float4 tangent : TANGENT;
    [[vk::location(5)]] uint4 joints : JOINTS;
    [[vk::location(6)]] float4 weights : WEIGHTS;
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

[[vk::binding(8, 0)]]
StructuredBuffer<float4x4> gJointMatrices;

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;

    float4 local_position = float4(input.position, 1.0);
    float3 local_normal = input.normal;
    float3 local_tangent = input.tangent.xyz;
    float weight_sum =
        input.weights.x + input.weights.y + input.weights.z + input.weights.w;
    if (weight_sum > 0.0001) {
        float4 weights = input.weights / weight_sum;
        float4x4 skin_matrix =
            gJointMatrices[input.joints.x] * weights.x +
            gJointMatrices[input.joints.y] * weights.y +
            gJointMatrices[input.joints.z] * weights.z +
            gJointMatrices[input.joints.w] * weights.w;
        local_position = mul(skin_matrix, local_position);
        local_normal = mul((float3x3)skin_matrix, local_normal);
        local_tangent = mul((float3x3)skin_matrix, local_tangent);
    }

    float4 worldPos = mul(modelMatrix, local_position);

    output.position = mul(viewProjMatrix, worldPos);
    output.color = input.color;
    output.texcoord = input.texcoord;

    // Transform normal to world space
    output.world_normal = normalize(mul((float3x3)modelMatrix, local_normal));

    // Transform tangent and compute bitangent
    output.world_tangent = normalize(mul((float3x3)modelMatrix, local_tangent));
    output.world_bitangent = cross(output.world_normal, output.world_tangent) * input.tangent.w;

    output.world_pos = worldPos.xyz;

    return output;
}
