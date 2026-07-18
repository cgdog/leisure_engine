struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]]
Texture2D gGBufferAlbedo;
[[vk::binding(0, 0)]]
SamplerState gGBufferAlbedoSampler;

[[vk::binding(1, 0)]]
Texture2D gGBufferNormal;
[[vk::binding(1, 0)]]
SamplerState gGBufferNormalSampler;

[[vk::binding(2, 0)]]
Texture2D gGBufferMaterial;
[[vk::binding(2, 0)]]
SamplerState gGBufferMaterialSampler;

[[vk::binding(3, 0)]]
Texture2D<float> gDepth;
[[vk::binding(3, 0)]]
SamplerState gDepthSampler;

struct ForwardPlusFrame {
    uint4 lightCounts;
    uint4 tileInfo;
    float4 ambient;
    float4 cameraPosTime;
    float4x4 view;
    float4x4 projection;
    float4x4 viewProj;
    float4x4 inverseViewProj;
    float4 screenSize;
};

struct ForwardLight {
    float4 positionRange;
    float4 directionOuterCos;
    float4 colorIntensity;
    float4 params;
    float4 extra;
};

struct ForwardTile {
    uint offset;
    uint count;
    uint padding0;
    uint padding1;
};

[[vk::binding(11, 0)]]
ConstantBuffer<ForwardPlusFrame> gForwardPlusFrame : register(b11);
[[vk::binding(12, 0)]]
StructuredBuffer<ForwardLight> gForwardPlusLights;
[[vk::binding(13, 0)]]
StructuredBuffer<ForwardTile> gForwardPlusTiles;
[[vk::binding(14, 0)]]
StructuredBuffer<uint> gForwardPlusLightIndices;

[[vk::binding(15, 0)]]
Texture2DArray<float> gLocalShadowMap;
[[vk::binding(15, 0)]]
SamplerState gLocalShadowSampler;

struct LocalShadowData {
    float4x4 lightViewProj[32];
    float4 shadowParams[32];
    int4 options;
};

[[vk::binding(16, 0)]]
ConstantBuffer<LocalShadowData> gLocalShadowData : register(b16);

[[vk::push_constant]]
cbuffer DeferredLightingConstants {
    float4x4 inverseViewProjMatrix;
    float3 cameraPos;
    float padding0;
    float2 screenSize;
    float2 padding1;
};

static const float PI = 3.14159265359;

float3 FresnelSchlick(float cosTheta, float3 F0) {
    return F0 + (1.0 - F0) *
        pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float DistributionGGX(float3 N, float3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * denom * denom, 0.0001);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = r * r / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 0.0001);
}

float GeometrySmith(float3 N, float3 V, float3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
        GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

float3 PBRLight(float3 N, float3 V, float3 L, float3 radiance,
                float3 albedo, float metallic, float roughness, float3 F0) {
    float3 H = normalize(V + L);
    float NDF = DistributionGGX(N, H, roughness);
    float G = GeometrySmith(N, V, L, roughness);
    float3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);
    float3 specular = NDF * G * F /
        max(4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0), 0.0001);
    float3 kD = (float3(1.0) - F) * (1.0 - metallic);
    return (kD * albedo / PI + specular) * radiance *
        max(dot(N, L), 0.0);
}

float3 ReconstructWorld(float2 uv, float depth) {
    float4 clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0,
                         depth, 1.0);
    float4 world = mul(inverseViewProjMatrix, clip);
    return world.xyz / max(world.w, 0.0001);
}

int SelectPointFace(float3 direction) {
    float3 a = abs(direction);
    if (a.x >= a.y && a.x >= a.z) return direction.x >= 0.0 ? 0 : 1;
    if (a.y >= a.x && a.y >= a.z) return direction.y >= 0.0 ? 2 : 3;
    return direction.z >= 0.0 ? 4 : 5;
}

float SampleShadowLayer(float3 worldPos, float3 N, float3 L, int layer) {
    if (layer < 0 || layer >= gLocalShadowData.options.x ||
        gLocalShadowData.options.z == 0) {
        return 0.0;
    }
    float4 lightClip = mul(
        gLocalShadowData.lightViewProj[layer],
        float4(worldPos, 1.0));
    float3 ndc = lightClip.xyz / lightClip.w;
    float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    if (ndc.z < 0.0 || ndc.z > 1.0 ||
        any(uv < float2(0.0)) || any(uv > float2(1.0))) {
        return 0.0;
    }
    float bias = max(
        gLocalShadowData.shadowParams[layer].z,
        gLocalShadowData.shadowParams[layer].z *
            (1.0 - max(dot(N, L), 0.0)));
    float texel = 1.0 / max(float(gLocalShadowData.options.y), 1.0);
    float shadow = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float depth = gLocalShadowMap.SampleLevel(
                gLocalShadowSampler,
                float3(uv + float2(x, y) * texel, float(layer)), 0.0);
            shadow += ndc.z - bias > depth ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

float3 AreaLightDirection(ForwardLight light, float3 worldPos,
                          out float attenuation) {
    float3 lightDir = normalize(light.directionOuterCos.xyz);
    float3 up = normalize(light.extra.xyz);
    if (abs(dot(up, lightDir)) > 0.96) up = float3(0.0, 1.0, 0.0);
    float3 right = normalize(cross(up, lightDir));
    up = normalize(cross(lightDir, right));
    float3 toPoint = worldPos - light.positionRange.xyz;
    float frontDepth = dot(toPoint, lightDir);
    float2 planePos = float2(dot(toPoint, right), dot(toPoint, up));
    int type = int(light.params.x + 0.5);
    float halfW = max(light.params.y * 0.5, 0.01);
    float halfH = type == 4 ? halfW : max(light.params.z * 0.5, 0.01);
    if (frontDepth < 0.0) {
        attenuation = 0.0;
        return -lightDir;
    }
    float2 clamped = clamp(planePos, float2(-halfW, -halfH),
                           float2(halfW, halfH));
    if (type == 4) {
        float len = length(planePos);
        clamped = len > halfW ? planePos / max(len, 0.0001) * halfW : planePos;
    }
    float3 closest = light.positionRange.xyz + right * clamped.x + up * clamped.y;
    float3 delta = closest - worldPos;
    float distance = length(delta);
    float rangeAttenuation = saturate(1.0 - distance / light.positionRange.w);
    float facing = saturate(dot(-delta / max(distance, 0.0001), lightDir));
    attenuation = rangeAttenuation * rangeAttenuation /
        max(distance * distance, 1.0) * facing;
    return delta / max(distance, 0.0001);
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float depth = gDepth.SampleLevel(gDepthSampler, input.texcoord, 0.0);
    if (depth >= 1.0) {
        return float4(gForwardPlusFrame.ambient.rgb *
                      gForwardPlusFrame.ambient.a, 1.0);
    }
    float4 albedoSample =
        gGBufferAlbedo.SampleLevel(gGBufferAlbedoSampler, input.texcoord, 0.0);
    float4 normalSample =
        gGBufferNormal.SampleLevel(gGBufferNormalSampler, input.texcoord, 0.0);
    float4 materialSample =
        gGBufferMaterial.SampleLevel(gGBufferMaterialSampler, input.texcoord, 0.0);

    float3 worldPos = ReconstructWorld(input.texcoord, depth);
    float3 N = normalize(normalSample.rgb * 2.0 - 1.0);
    float roughness = clamp(normalSample.a, 0.04, 1.0);
    float metallic = saturate(materialSample.r);
    float3 albedo = albedoSample.rgb;
    if (materialSample.a > 0.5) {
        return float4(albedo, albedoSample.a);
    }
    float3 V = normalize(cameraPos - worldPos);
    float3 F0 = lerp(float3(0.04), albedo, metallic);

    float2 pixel = clamp(
        input.position.xy, float2(0.0),
        max(gForwardPlusFrame.screenSize.xy - float2(1.0), float2(0.0)));
    uint tileSize = max(gForwardPlusFrame.tileInfo.z, 1u);
    uint tileX = min(uint(pixel.x) / tileSize,
                     max(gForwardPlusFrame.tileInfo.x, 1u) - 1u);
    uint tileY = min(uint(pixel.y) / tileSize,
                     max(gForwardPlusFrame.tileInfo.y, 1u) - 1u);
    ForwardTile tile =
        gForwardPlusTiles[tileY * gForwardPlusFrame.tileInfo.x + tileX];

    float3 direct = float3(0.0);
    for (uint i = 0; i < tile.count; ++i) {
        uint lightIndex = gForwardPlusLightIndices[tile.offset + i];
        if (lightIndex >= gForwardPlusFrame.lightCounts.x) continue;
        ForwardLight light = gForwardPlusLights[lightIndex];
        int type = int(light.params.x + 0.5);
        float3 L = float3(0.0);
        float attenuation = 1.0;
        int shadowLayer = -1;
        if (type == 0) {
            L = normalize(light.directionOuterCos.xyz);
        } else if (type == 1) {
            float3 delta = light.positionRange.xyz - worldPos;
            float distance = length(delta);
            L = delta / max(distance, 0.0001);
            float rangeAttenuation = saturate(1.0 - distance / light.positionRange.w);
            attenuation = rangeAttenuation * rangeAttenuation /
                max(distance * distance, 1.0);
            shadowLayer = int(light.params.y + 0.5);
            if (shadowLayer >= 0) shadowLayer += SelectPointFace(-L);
        } else if (type == 2) {
            float3 delta = light.positionRange.xyz - worldPos;
            float distance = length(delta);
            L = delta / max(distance, 0.0001);
            float outerCos = light.directionOuterCos.w;
            float innerCos = light.params.y;
            float spot = saturate((dot(-L, normalize(light.directionOuterCos.xyz)) - outerCos) /
                                  max(innerCos - outerCos, 0.0001));
            float rangeAttenuation = saturate(1.0 - distance / light.positionRange.w);
            attenuation = spot * spot * rangeAttenuation * rangeAttenuation /
                max(distance * distance, 1.0);
            shadowLayer = int(light.params.z + 0.5);
        } else {
            L = AreaLightDirection(light, worldPos, attenuation);
            shadowLayer = int(light.params.w + 0.5);
        }
        if (attenuation <= 0.0) continue;
        float shadow = SampleShadowLayer(worldPos, N, L, shadowLayer);
        float3 radiance = light.colorIntensity.rgb *
            light.colorIntensity.w * attenuation * (1.0 - shadow);
        direct += PBRLight(N, V, L, radiance, albedo, metallic, roughness, F0);
    }

    float3 ambient =
        albedo * gForwardPlusFrame.ambient.rgb * gForwardPlusFrame.ambient.a;
    float3 color = ambient + direct;
    return float4(color, albedoSample.a);
}
