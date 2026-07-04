struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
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
    float3 lightDirection = normalize(float3(0.45, 0.9, 0.65));
    float diffuse = max(dot(normal, lightDirection), 0.0);
    float3 color = baseColor.rgb * input.color;
    return float4(color * (0.35 + 0.65 * diffuse), baseColor.a);
}
