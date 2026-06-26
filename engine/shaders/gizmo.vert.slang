struct VSInput {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 color : COLOR;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
};

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 baseColorFactor;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    const float4 worldPosition = mul(modelMatrix, float4(input.position, 1.0));
    output.position = mul(viewProjMatrix, worldPosition);
    output.color = input.color * baseColorFactor.rgb;
    return output;
}
