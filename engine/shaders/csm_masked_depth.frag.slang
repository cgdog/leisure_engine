struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD;
};

[[vk::binding(0, 0)]] Sampler2D gAlbedoMap : register(t0) : register(s0);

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
        alpha *= gAlbedoMap.Sample(input.texcoord).a;
    }
    if (alpha < alphaCutoff) {
        discard;
    }
}
