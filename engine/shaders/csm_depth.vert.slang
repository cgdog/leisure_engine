struct VSInput {
    float3 position : POSITION;
};

[[vk::push_constant]]
cbuffer ShadowPushConstants {
    float4x4 modelMatrix;
    float4x4 lightViewProjMatrix;
};

[shader("vertex")]
float4 main(VSInput input) : SV_Position {
    float4 world_position = mul(modelMatrix, float4(input.position, 1.0));
    return mul(lightViewProjMatrix, world_position);
}
