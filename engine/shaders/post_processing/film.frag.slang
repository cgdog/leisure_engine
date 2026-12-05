struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Sampler2D gSource : register(t0) : register(s0);
[[vk::binding(1, 0)]] Sampler2D gPupilView1 : register(t1) : register(s1);
[[vk::binding(2, 0)]] Sampler2D gPupilView2 : register(t2) : register(s2);
[[vk::binding(3, 0)]] Sampler2D gPupilView3 : register(t3) : register(s3);
[[vk::binding(4, 0)]] Sampler2D gPupilView4 : register(t4) : register(s4);

[[vk::push_constant]]
cbuffer FilmConstants {
    float4 gSourceUvTransform;
    int sampleCount;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 uv = input.texcoord * gSourceUvTransform.zw + gSourceUvTransform.xy;
    float4 radiance = gSource.Sample(uv) + gPupilView1.Sample(uv) + gPupilView2.Sample(uv);
    if (sampleCount == 5) {
        radiance += gPupilView3.Sample(uv) + gPupilView4.Sample(uv);
    }
    return radiance / float(sampleCount);
}
