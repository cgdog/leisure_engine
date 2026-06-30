#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/core/layer.h"
#include "leisure/core/transform.h"
#include "leisure/render/handles.h"
#include "leisure/render/material.h"

namespace leisure {

/**
 * @brief Lighting parameters used by legacy example helpers.
 *
 * Packed as push constants after the model matrix.
 * Total size: 80 bytes (aligned to 16-byte boundaries).
 */
struct LightingParams {
    Vec3 light_dir = Vec3(0.5f, 1.0f, 0.8f);
    float padding1 = 0.0f;
    Vec3 light_color = Vec3(1.0f, 0.95f, 0.9f);
    float light_intensity = 1.0f;
    Vec3 ambient_color = Vec3(0.15f, 0.15f, 0.2f);
    float padding3 = 0.0f;
    Vec3 camera_pos = Vec3(0.0f, 0.0f, 3.0f);
    float padding4 = 0.0f;
    float shininess = 64.0f;
    int32_t use_texture = 1;
    Vec2 padding5 = Vec2(0.0f);
};

static_assert(sizeof(LightingParams) == 80,
              "LightingParams must be 80 bytes (5 * vec4)");

/**
 * @brief Per-frame parameters.
 */
struct FrameParams {
    Mat4 view_proj = Mat4(1.0f);
    Mat4 view = Mat4(1.0f);
    Mat4 projection = Mat4(1.0f);
    Vec3 camera_pos = Vec3(0.0f, 0.0f, 3.0f);
    float time = 0.0f;
};

static_assert(sizeof(Mat4) == 64, "Mat4 must be 64 bytes");

struct BoundingSphere {
    Vec3 center = Vec3(0.0f);
    float radius = 0.0f;
};

struct DirectionalLight {
    Vec3 direction = Normalize(Vec3(0.5f, 1.0f, 0.8f));
    float intensity = 1.0f;
    Vec3 color = Vec3(1.0f);
    float padding = 0.0f;
};

struct PointLight {
    Vec3 position = Vec3(0.0f);
    float range = 10.0f;
    Vec3 color = Vec3(1.0f);
    float intensity = 1.0f;
    bool casts_shadow = false;
    float shadow_bias = 0.0015f;
};

struct SpotLight {
    Vec3 position = Vec3(0.0f);
    float range = 15.0f;
    Vec3 direction = Vec3(0.0f, -1.0f, 0.0f);
    float inner_cone_angle = Radians(18.0f);
    Vec3 color = Vec3(1.0f);
    float intensity = 1.0f;
    float outer_cone_angle = Radians(28.0f);
    bool casts_shadow = false;
    float shadow_bias = 0.0015f;
};

enum class AreaLightShape : uint32_t {
    Rectangle = 0,
    Circle = 1,
};

struct AreaLight {
    AreaLightShape shape = AreaLightShape::Rectangle;
    Vec3 position = Vec3(0.0f);
    float range = 12.0f;
    Vec3 direction = Vec3(0.0f, -1.0f, 0.0f);
    float width = 2.0f;
    Vec3 up = Vec3(0.0f, 1.0f, 0.0f);
    float height = 2.0f;
    Vec3 color = Vec3(1.0f);
    float intensity = 1.0f;
    bool casts_shadow = false;
    float shadow_bias = 0.0015f;
};

struct ForwardPlusConfig {
    bool enabled = true;
    uint32_t tile_size = 16;
    uint32_t max_lights = 128;
    uint32_t max_lights_per_tile = 64;
};

struct AmbientLight {
    Vec3 color = Vec3(0.15f, 0.15f, 0.2f);
    float intensity = 1.0f;
};

struct FogParams {
    bool enabled = false;
    Vec3 color = Vec3(0.55f, 0.62f, 0.72f);
    float density = 0.02f;
    float start = 10.0f;
    float end = 100.0f;
};

struct RenderEnvironment {
    TextureHandle skybox = INVALID_TEXTURE;
    TextureHandle irradiance = INVALID_TEXTURE;
    TextureHandle prefiltered = INVALID_TEXTURE;
    TextureHandle brdf_lut = INVALID_TEXTURE;
    float intensity = 1.0f;
};

/**
 * @brief Normalized viewport rectangle.
 *
 * Coordinates are relative to the render target, in the range [0, 1].
 */
struct RenderViewport {
    float x = 0.0f;
    float y = 0.0f;
    float width = 1.0f;
    float height = 1.0f;
};

/**
 * @brief Camera-dependent state for one view of a frame.
 */
struct RenderView {
    FrameParams frame;
    RenderViewport viewport;
    LayerMask layer_mask = kAllLayers;
};

/**
 * @brief Per-instance data consumed by built-in instanced shaders.
 */
struct InstanceData {
    Mat4 transform = Mat4(1.0f);
    Vec4 color = Vec4(1.0f);
};

static_assert(sizeof(InstanceData) == 80,
              "InstanceData must match the shader storage-buffer layout");

/**
 * @brief Draw call submission data.
 */
struct DrawCall {
    PipelineHandle pipeline = INVALID_PIPELINE;
    MeshHandle mesh = INVALID_MESH;
    Transform transform;
    MaterialParameters material;
    FrameParams frame;
    LayerMask layer_mask = kDefaultLayer;
    bool frustum_culling = true;
    uint32_t submesh_index = 0;
    InstanceBufferHandle instance_buffer = INVALID_INSTANCE_BUFFER;
    uint32_t instance_count = 1;
};

/**
 * @brief Extracted render data for one frame.
 *
 * This is deliberately plain data so it can later be produced on worker threads
 * and consumed by the renderer on the render thread.
 */
struct RenderFrameData {
    FrameParams frame;
    AmbientLight ambient;
    FogParams fog;
    std::vector<DirectionalLight> directional_lights;
    std::vector<PointLight> point_lights;
    std::vector<SpotLight> spot_lights;
    std::vector<AreaLight> area_lights;
    ForwardPlusConfig forward_plus;
    RenderEnvironment environment;
    std::vector<RenderView> views;
    std::vector<DrawCall> draws;
    Vec4 clear_color = Vec4(0.1f, 0.1f, 0.2f, 1.0f);
    bool frustum_culling_enabled = true;
};

} // namespace leisure
