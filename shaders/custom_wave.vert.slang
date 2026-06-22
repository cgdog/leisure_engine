struct VSInput {
    float3 position : POSITION;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 normal : NORMAL;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_normal : NORMAL;
};

[[vk::push_constant]]
cbuffer CustomMaterialConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 tint;
    float time;
    float waveStrength;
    float2 padding;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;

    float wave = sin(input.position.x * 10.0 + time * 3.0) * waveStrength;
    float3 local_pos = input.position + input.normal * wave;
    float4 world_pos = mul(modelMatrix, float4(local_pos, 1.0));

    output.position = mul(viewProjMatrix, world_pos);
    output.color = input.color;
    output.texcoord = input.texcoord;
    output.world_normal = normalize(mul((float3x3)modelMatrix, input.normal));
    return output;
}
