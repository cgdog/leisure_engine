struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD;
};

[[vk::binding(0, 0)]]
Texture2D gAlbedoMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gAlbedoSampler;

[[vk::push_constant]]
cbuffer ShadowPushConstants {
    float4x4 modelMatrix;
    float4x4 lightViewProjMatrix;
    float4 baseColorFactor;
    int alphaPacked;
    int useAlbedoTexture;
};

[shader("fragment")]
void main(PSInput input) {
    const float alphaCutoff =
        float((uint(alphaPacked) >> 8u) & 0xffffu) / 65535.0;
    float alpha = baseColorFactor.a;
    if (useAlbedoTexture != 0) {
        alpha *= gAlbedoMap.Sample(gAlbedoSampler, input.texcoord).a;
    }
    if (alpha < alphaCutoff) {
        discard;
    }
}
