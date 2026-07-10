struct VSInput {
    [[vk::location(0)]] float3 position : POSITION;
};

struct VSOutput {
    float4 position : SV_Position;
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
    return output;
}
