struct VSInput {
    float3 position : POSITION;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 normal : NORMAL;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : NORMAL;
};

[[vk::push_constant]]
cbuffer SceneConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 baseColor;
    float3 lightDir;
    float lightIntensity;
    float3 ambientColor;
    float padding;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    float4 world_position = mul(modelMatrix, float4(input.position, 1.0));
    output.position = mul(viewProjMatrix, world_position);
    output.worldPosition = world_position.xyz;
    output.worldNormal = normalize(mul((float3x3)modelMatrix, input.normal));
    return output;
}
