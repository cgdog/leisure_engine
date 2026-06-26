#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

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
    glm::vec3 light_dir = glm::vec3(0.5f, 1.0f, 0.8f);
    float padding1 = 0.0f;
    glm::vec3 light_color = glm::vec3(1.0f, 0.95f, 0.9f);
    float light_intensity = 1.0f;
    glm::vec3 ambient_color = glm::vec3(0.15f, 0.15f, 0.2f);
    float padding3 = 0.0f;
    glm::vec3 camera_pos = glm::vec3(0.0f, 0.0f, 3.0f);
    float padding4 = 0.0f;
    float shininess = 64.0f;
    int32_t use_texture = 1;
    glm::vec2 padding5 = glm::vec2(0.0f);
};

static_assert(sizeof(LightingParams) == 80,
              "LightingParams must be 80 bytes (5 * vec4)");

/**
 * @brief Per-frame parameters.
 */
struct FrameParams {
    glm::mat4 view_proj = glm::mat4(1.0f);
    glm::mat4 view = glm::mat4(1.0f);
    glm::mat4 projection = glm::mat4(1.0f);
    glm::vec3 camera_pos = glm::vec3(0.0f, 0.0f, 3.0f);
    float time = 0.0f;
};

static_assert(sizeof(glm::mat4) == 64, "glm::mat4 must be 64 bytes");

struct BoundingSphere {
    glm::vec3 center = glm::vec3(0.0f);
    float radius = 0.0f;
};

struct DirectionalLight {
    glm::vec3 direction = glm::normalize(glm::vec3(0.5f, 1.0f, 0.8f));
    float intensity = 1.0f;
    glm::vec3 color = glm::vec3(1.0f);
    float padding = 0.0f;
};

struct PointLight {
    glm::vec3 position = glm::vec3(0.0f);
    float range = 10.0f;
    glm::vec3 color = glm::vec3(1.0f);
    float intensity = 1.0f;
    bool casts_shadow = false;
    float shadow_bias = 0.0015f;
};

struct SpotLight {
    glm::vec3 position = glm::vec3(0.0f);
    float range = 15.0f;
    glm::vec3 direction = glm::vec3(0.0f, -1.0f, 0.0f);
    float inner_cone_angle = glm::radians(18.0f);
    glm::vec3 color = glm::vec3(1.0f);
    float intensity = 1.0f;
    float outer_cone_angle = glm::radians(28.0f);
    bool casts_shadow = false;
    float shadow_bias = 0.0015f;
};

enum class AreaLightShape : uint32_t {
    Rectangle = 0,
    Circle = 1,
};

struct AreaLight {
    AreaLightShape shape = AreaLightShape::Rectangle;
    glm::vec3 position = glm::vec3(0.0f);
    float range = 12.0f;
    glm::vec3 direction = glm::vec3(0.0f, -1.0f, 0.0f);
    float width = 2.0f;
    glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f);
    float height = 2.0f;
    glm::vec3 color = glm::vec3(1.0f);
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
    glm::vec3 color = glm::vec3(0.15f, 0.15f, 0.2f);
    float intensity = 1.0f;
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
    glm::mat4 transform = glm::mat4(1.0f);
    glm::vec4 color = glm::vec4(1.0f);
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
    std::vector<DirectionalLight> directional_lights;
    std::vector<PointLight> point_lights;
    std::vector<SpotLight> spot_lights;
    std::vector<AreaLight> area_lights;
    ForwardPlusConfig forward_plus;
    RenderEnvironment environment;
    std::vector<RenderView> views;
    std::vector<DrawCall> draws;
    glm::vec4 clear_color = glm::vec4(0.1f, 0.1f, 0.2f, 1.0f);
    bool frustum_culling_enabled = true;
};

} // namespace leisure
