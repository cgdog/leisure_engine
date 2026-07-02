struct VSInput {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 color : COLOR;
    [[vk::location(2)]] float2 texcoord : TEXCOORD;
    [[vk::location(3)]] float3 normal : NORMAL;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 worldNormal : NORMAL;
};

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    float4 worldPosition = mul(modelMatrix, float4(input.position, 1.0));
    output.position = mul(viewProjMatrix, worldPosition);
    output.color = input.color;
    output.texcoord = input.texcoord;
    output.worldNormal = normalize(mul((float3x3)modelMatrix, input.normal));
    return output;
}
