struct VSInput {
    float3 position : POSITION;
};

struct VSOutput {
    float4 position : SV_Position;
    float2 ndc : TEXCOORD0;
};

[[vk::push_constant]]
cbuffer SkyboxConstants {
    float4x4 inverseViewProjMatrix;
    float3 cameraPos;
    float skyboxIntensity;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;

    float2 ndc = input.position.xy;
    output.position = float4(ndc, 1.0, 1.0);
    output.ndc = ndc;

    return output;
}
