struct PSInput {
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

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float stripe = 0.5 + 0.5 * sin((input.texcoord.x + input.texcoord.y) * 24.0 + time * 4.0);
    float ndotl = saturate(dot(normalize(input.world_normal), normalize(float3(0.4, 0.8, 0.3))));
    float3 color = lerp(tint.rgb * 0.35, tint.rgb, stripe) * (0.25 + ndotl * 0.75);
    return float4(color, tint.a);
}
