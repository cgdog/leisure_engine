// Fragment shader for equirectangular-to-cube map conversion
// Samples the equirectangular HDR map and writes to cube map face.

struct PSInput {
    float4 position : SV_Position;
    float3 world_pos : TEXCOORD0;
};

[[vk::binding(0, 0)]]
Texture2D gEquirectMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gEquirectSampler;

static const float PI = 3.14159265359;

// Convert direction to equirectangular UV
float2 DirToEquirectUV(float3 dir) {
    float phi = acos(dir.y);
    float theta = atan2(dir.z, dir.x);
    return float2(theta / (2.0 * PI) + 0.5, phi / PI);
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 dir = normalize(input.world_pos);
    float2 uv = DirToEquirectUV(dir);
    float3 color = gEquirectMap.Sample(gEquirectSampler, uv).rgb;
    return float4(color, 1.0);
}
