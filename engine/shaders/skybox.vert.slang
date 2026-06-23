struct VSInput {
    float3 position : POSITION;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 direction : TEXCOORD0;
};

[[vk::push_constant]]
cbuffer SkyboxConstants {
    float4x4 viewProjMatrix;
    float skyboxIntensity;
    float3 padding;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;

    float4 clip_pos = mul(viewProjMatrix, float4(input.position, 1.0));
    output.position = clip_pos.xyww;
    output.direction = input.position;

    return output;
}
