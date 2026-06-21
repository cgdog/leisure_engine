// Fragment shader for Blinn-Phong lighting with optional texture
// Supports textured and non-textured primitives with a single shader

struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 world_pos : TEXCOORD1;
    float3 world_normal : NORMAL;
};

// Combined image sampler at binding 0 (only used when texture is bound)
[[vk::binding(0, 0)]]
Texture2D gTexture : register(t0);
[[vk::binding(0, 0)]]
SamplerState gSampler;

// Light and material parameters as push constants (after model matrix and view-projection matrix)
[[vk::push_constant]]
cbuffer LightingConstants {
    float4x4 modelMatrix;     // offset 0
    float4x4 viewProjMatrix;  // offset 64
    // Packed lighting data after viewProjMatrix (offset 128)
    float3 lightDir;          // offset 128
    float padding1;
    float3 lightColor;        // offset 144
    float padding2;
    float3 ambientColor;      // offset 160
    float padding3;
    float3 cameraPos;         // offset 176
    float padding4;
    float shininess;          // offset 192
    int useTexture;           // offset 196
    float2 padding5;
};

static const float3 light_dir = lightDir;
static const float3 light_color = lightColor;
static const float3 ambient_color = ambientColor;
static const float3 camera_pos = cameraPos;
static const float mat_shininess = shininess;
static const bool use_texture = useTexture != 0;

float3 BlinnPhong(float3 normal, float3 view_dir, float3 light_dir,
                  float3 light_color, float3 ambient, float3 diffuse_color,
                  float3 specular_color, float shininess) {
    // Normalize inputs
    float3 N = normalize(normal);
    float3 L = normalize(light_dir);
    float3 V = normalize(view_dir);

    // Ambient
    float3 ambient_term = ambient * diffuse_color;

    // Diffuse (Lambert)
    float NdotL = max(dot(N, L), 0.0);
    float3 diffuse_term = light_color * diffuse_color * NdotL;

    // Specular (Blinn-Phong half-vector)
    float3 H = normalize(L + V);
    float NdotH = max(dot(N, H), 0.0);
    float3 specular_term = light_color * specular_color * pow(NdotH, shininess);

    return ambient_term + diffuse_term + specular_term;
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 N = normalize(input.world_normal);
    float3 V = normalize(camera_pos - input.world_pos);

    // Base color: from texture if available, otherwise from vertex color
    float3 diffuse_color;
    if (use_texture) {
        float4 tex_color = gTexture.Sample(gSampler, input.texcoord);
        diffuse_color = tex_color.rgb * input.color;
    } else {
        diffuse_color = input.color;
    }

    // White specular highlight
    float3 specular_color = float3(1.0, 1.0, 1.0);

    float3 lit_color = BlinnPhong(N, V, light_dir, light_color, ambient_color,
                                  diffuse_color, specular_color, mat_shininess);

    return float4(lit_color, 1.0);
}
