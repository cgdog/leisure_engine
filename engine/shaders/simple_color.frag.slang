struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float3 worldNormal : NORMAL;
};

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 baseColor;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 normal = normalize(input.worldNormal);
    float3 lightDirection = normalize(float3(0.5, 1.0, 0.7));
    float lighting = 0.25 + 0.75 * max(dot(normal, lightDirection), 0.0);
    return float4(baseColor.rgb * input.color * lighting, baseColor.a);
}
