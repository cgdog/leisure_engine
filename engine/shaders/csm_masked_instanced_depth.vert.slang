struct VSInput {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 color : COLOR;
    [[vk::location(2)]] float2 texcoord : TEXCOORD;
    uint instanceID : SV_InstanceID;
};

struct VSOutput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD;
};

struct InstanceData {
    float4x4 transform;
    float4 color;
};

[[vk::binding(1, 0)]]
StructuredBuffer<InstanceData> gInstanceData : register(t1);

[[vk::push_constant]]
cbuffer ShadowPushConstants {
    float4x4 modelMatrix;
    float4x4 lightViewProjMatrix;
    float4 baseColorFactor;
    int alphaPacked;
    int useAlbedoTexture;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    InstanceData instance = gInstanceData[input.instanceID];
    float4x4 world_matrix = mul(modelMatrix, instance.transform);
    float4 world_position = mul(world_matrix, float4(input.position, 1.0));
    output.position = mul(lightViewProjMatrix, world_position);
    output.texcoord = input.texcoord;
    return output;
}
