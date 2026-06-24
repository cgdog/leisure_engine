struct PSInput {
    float4 position : SV_Position;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : NORMAL;
};

[[vk::binding(0, 0)]]
Texture2DArray<float> gShadowMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gShadowSampler;

struct ShadowData {
    float4x4 lightViewProj[4];
    float4x4 viewMatrix;
    float4 cascadeSplits;
    float4 shadowParams;
    int4 shadowOptions;
};

[[vk::binding(1, 0)]]
ConstantBuffer<ShadowData> gShadowData : register(b1);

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

static const float3 CASCADE_COLORS[4] = {
    float3(1.0, 0.45, 0.45),
    float3(0.45, 1.0, 0.45),
    float3(0.45, 0.65, 1.0),
    float3(1.0, 0.85, 0.35)
};

int SelectCascade(float view_depth) {
    int cascade = max(gShadowData.shadowOptions.x - 1, 0);
    for (int i = 0; i < gShadowData.shadowOptions.x; ++i) {
        if (view_depth <= gShadowData.cascadeSplits[i]) {
            cascade = i;
            break;
        }
    }
    return cascade;
}

float SampleShadow(float3 world_position, float3 normal, int cascade) {
    if (gShadowData.shadowParams.w < 0.5) return 0.0;

    float4 light_clip = mul(
        gShadowData.lightViewProj[cascade],
        float4(world_position, 1.0));
    float3 ndc = light_clip.xyz / light_clip.w;
    float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    if (ndc.z < 0.0 || ndc.z > 1.0 ||
        any(uv < float2(0.0, 0.0)) ||
        any(uv > float2(1.0, 1.0))) {
        return 0.0;
    }

    float3 N = normalize(normal);
    float3 L = normalize(lightDir);
    float bias = max(
        gShadowData.shadowParams.x,
        gShadowData.shadowParams.y * (1.0 - max(dot(N, L), 0.0)));
    float texel = 1.0 / max(gShadowData.shadowParams.z, 1.0);

    float shadow = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float depth = gShadowMap.SampleLevel(
                gShadowSampler,
                float3(uv + float2(x, y) * texel, float(cascade)),
                0.0);
            shadow += ndc.z - bias > depth ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 N = normalize(input.worldNormal);
    float3 L = normalize(lightDir);
    float view_depth = abs(mul(
        gShadowData.viewMatrix,
        float4(input.worldPosition, 1.0)).z);
    int cascade = SelectCascade(view_depth);
    float shadow = SampleShadow(input.worldPosition, N, cascade);

    float diffuse = max(dot(N, L), 0.0);
    float3 color = baseColor.rgb * (
        ambientColor + (1.0 - shadow) * diffuse * lightIntensity);
    if (gShadowData.shadowOptions.y != 0) {
        color *= lerp(float3(1.0, 1.0, 1.0), CASCADE_COLORS[cascade], 0.35);
    }
    return float4(color, 1.0);
}
