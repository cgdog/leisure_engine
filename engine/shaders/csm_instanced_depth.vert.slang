struct VSInput {
    float3 position : POSITION;
    uint instanceID : SV_InstanceID;
};

struct InstanceData {
    float4x4 transform;
    float4 color;
};

[[vk::binding(0, 0)]]
StructuredBuffer<InstanceData> gInstanceData;

[[vk::push_constant]]
cbuffer ShadowPushConstants {
    float4x4 modelMatrix;
    float4x4 lightViewProjMatrix;
};

[shader("vertex")]
float4 main(VSInput input) : SV_Position {
    InstanceData instance = gInstanceData[input.instanceID];
    float4x4 world_matrix = mul(modelMatrix, instance.transform);
    float4 world_position = mul(world_matrix, float4(input.position, 1.0));
    return mul(lightViewProjMatrix, world_position);
}
