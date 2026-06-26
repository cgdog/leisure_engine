struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
};

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 baseColorFactor;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    return float4(input.color, baseColorFactor.a);
}
