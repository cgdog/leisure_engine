struct VSOutput { float4 position:SV_Position; float2 texcoord:TEXCOORD0; };
[[vk::binding(0,0)]] Sampler2D gSource : register(t0) : register(s0);
[[vk::push_constant]] cbuffer TransferParams { float4 gSourceUvTransform; int encode; };
[shader("fragment")]
float4 main(VSOutput input):SV_Target {
    float4 c=gSource.Sample(input.texcoord*gSourceUvTransform.zw+gSourceUvTransform.xy);
    float3 rgb=max(c.rgb,0.0);
    if(encode!=0) rgb=select(rgb<=0.0031308,rgb*12.92,1.055*pow(rgb,1.0/2.4)-0.055);
    else rgb=select(rgb<=0.04045,rgb/12.92,pow((rgb+0.055)/1.055,2.4));
    return float4(rgb,c.a);
}
