struct VSInput {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 color : COLOR;
    [[vk::location(2)]] float2 texcoord : TEXCOORD;
    [[vk::location(3)]] float3 normal : NORMAL;
    uint instanceID : SV_InstanceID;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float3 worldNormal : NORMAL;
};

struct InstanceData {
    float4x4 transform;
    float4 color;
};

[[vk::binding(0, 0)]]
StructuredBuffer<InstanceData> gInstanceData;

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    InstanceData instance = gInstanceData[input.instanceID];
    float4x4 worldMatrix = mul(modelMatrix, instance.transform);
    float4 worldPosition = mul(worldMatrix, float4(input.position, 1.0));
    output.position = mul(viewProjMatrix, worldPosition);
    output.color = input.color * instance.color.rgb;
    output.worldNormal =
        normalize(mul((float3x3)worldMatrix, input.normal));
    return output;
}
