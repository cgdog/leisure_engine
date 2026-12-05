#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/core/layer.h"
#include "leisure/core/gaussian_asset.h"
#include "leisure/render/handles.h"
#include "leisure/render/material.h"

namespace leisure {

/**
 * @brief Per-frame parameters.
 */
struct FrameParams {
  /** Combined projection and view matrix. */
  Mat4 view_proj = Mat4(1.0f);
  /** World-to-view matrix. */
  Mat4 view = Mat4(1.0f);
  /** View-to-clip projection matrix. */
  Mat4 projection = Mat4(1.0f);
  /** World-space camera position. */
  Vec3 camera_pos = Vec3(0.0f, 0.0f, 3.0f);
  /** Engine runtime in seconds. */
  float time = 0.0f;
};

static_assert(sizeof(Mat4) == 64, "Mat4 must be 64 bytes");

/** Bounding sphere used for view-frustum culling. */
struct BoundingSphere {
  /** Sphere center in the coordinate space expected by the caller. */
  Vec3 center = Vec3(0.0f);
  /** Nonnegative sphere radius. */
  float radius = 0.0f;
};

/** Directional light extracted into immutable frame data. */
struct DirectionalLight {
  /** Normalized direction from the surface toward the light. */
  Vec3 direction = Normalize(Vec3(0.5f, 1.0f, 0.8f));
  /** Scalar light intensity. */
  float intensity = 1.0f;
  /** Linear RGB light color. */
  Vec3 color = Vec3(1.0f);
  /** Explicit alignment padding; do not use for application data. */
  float padding = 0.0f;
};

/** Omnidirectional point light extracted into immutable frame data. */
struct PointLight {
  /** World-space light position. */
  Vec3 position = Vec3(0.0f);
  /** Maximum influence distance in world units. */
  float range = 10.0f;
  /** Linear RGB light color. */
  Vec3 color = Vec3(1.0f);
  /** Scalar light intensity. */
  float intensity = 1.0f;
  /** Whether the renderer should allocate and render a shadow map. */
  bool casts_shadow = false;
  /** Depth bias applied while evaluating the light's shadow. */
  float shadow_bias = 0.0015f;
};

/** Cone-shaped spot light extracted into immutable frame data. */
struct SpotLight {
  /** World-space light position. */
  Vec3 position = Vec3(0.0f);
  /** Maximum influence distance in world units. */
  float range = 15.0f;
  /** World-space direction in which the cone points. */
  Vec3 direction = Vec3(0.0f, -1.0f, 0.0f);
  /** Fully illuminated cone half-angle in radians. */
  float inner_cone_angle = Radians(18.0f);
  /** Linear RGB light color. */
  Vec3 color = Vec3(1.0f);
  /** Scalar light intensity. */
  float intensity = 1.0f;
  /** Outer cone half-angle in radians. */
  float outer_cone_angle = Radians(28.0f);
  /** Whether the renderer should allocate and render a shadow map. */
  bool casts_shadow = false;
  /** Depth bias applied while evaluating the light's shadow. */
  float shadow_bias = 0.0015f;
};

/** Supported emitter shapes for an area light. */
enum class AreaLightShape : uint32_t {
  Rectangle = 0,
  Circle = 1,
};

/** Finite area light extracted into immutable frame data. */
struct AreaLight {
  /** Geometry used for the emitting surface. */
  AreaLightShape shape = AreaLightShape::Rectangle;
  /** World-space center of the emitting surface. */
  Vec3 position = Vec3(0.0f);
  /** Maximum influence distance in world units. */
  float range = 12.0f;
  /** World-space direction in which the surface emits. */
  Vec3 direction = Vec3(0.0f, -1.0f, 0.0f);
  /** Emitter width in world units. */
  float width = 2.0f;
  /** World-space up direction defining emitter orientation. */
  Vec3 up = Vec3(0.0f, 1.0f, 0.0f);
  /** Emitter height in world units. */
  float height = 2.0f;
  /** Linear RGB light color. */
  Vec3 color = Vec3(1.0f);
  /** Scalar light intensity. */
  float intensity = 1.0f;
  /** Whether the renderer should allocate and render a shadow map. */
  bool casts_shadow = false;
  /** Depth bias applied while evaluating the light's shadow. */
  float shadow_bias = 0.0015f;
};

/** Forward+ tiled-light culling configuration for a frame. */
struct ForwardPlusConfig {
  /** Enables tiled local-light culling when supported by the renderer. */
  bool enabled = true;
  /** Width and height, in pixels, of each square screen tile. */
  uint32_t tile_size = 16;
  /** Maximum number of local lights uploaded for the frame. */
  uint32_t max_lights = 128;
  /** Maximum number of light indices stored for one tile. */
  uint32_t max_lights_per_tile = 64;
};

/** Uniform ambient illumination applied to the scene. */
struct AmbientLight {
  /** Linear RGB ambient color. */
  Vec3 color = Vec3(0.15f, 0.15f, 0.2f);
  /** Scalar multiplier applied to the ambient color. */
  float intensity = 1.0f;
};

/** Distance-fog parameters extracted into immutable frame data. */
struct FogParams {
  /** Enables fog evaluation. */
  bool enabled = false;
  /** Linear RGB fog color. */
  Vec3 color = Vec3(0.55f, 0.62f, 0.72f);
  /** Exponential fog density. */
  float density = 0.02f;
  /** Distance at which linear fog begins. */
  float start = 10.0f;
  /** Distance at which linear fog reaches full opacity. */
  float end = 100.0f;
};

/** Image-based-lighting and skybox resources used for a frame. */
struct RenderEnvironment {
  /** Cubemap rendered as the scene background. */
  TextureHandle skybox = INVALID_TEXTURE;
  /** Diffuse irradiance cubemap. */
  TextureHandle irradiance = INVALID_TEXTURE;
  /** Prefiltered specular environment cubemap. */
  TextureHandle prefiltered = INVALID_TEXTURE;
  /** Split-sum BRDF integration lookup texture. */
  TextureHandle brdf_lut = INVALID_TEXTURE;
  /** Scalar multiplier applied to environment lighting. */
  float intensity = 1.0f;
};

/**
 * @brief Normalized viewport rectangle.
 *
 * Coordinates are relative to the render target, in the range [0, 1].
 */
struct RenderViewport {
  /** Normalized horizontal origin. */
  float x = 0.0f;
  /** Normalized vertical origin. */
  float y = 0.0f;
  /** Normalized viewport width. */
  float width = 1.0f;
  /** Normalized viewport height. */
  float height = 1.0f;
};

/**
 * @brief Camera-dependent state for one view of a frame.
 */
struct RenderView {
  /** Camera matrices and position for this view. */
  FrameParams frame;
  /** Portion of the target rendered by this view. */
  RenderViewport viewport;
  /** Scene layers visible to this view. */
  LayerMask layer_mask = kAllLayers;
};

/**
 * @brief Per-instance data consumed by built-in instanced shaders.
 */
struct InstanceData {
  /** Object-to-world matrix for the instance. */
  Mat4 transform = Mat4(1.0f);
  /** Per-instance linear RGBA tint. */
  Vec4 color = Vec4(1.0f);
};

static_assert(sizeof(InstanceData) == 80,
              "InstanceData must match the shader storage-buffer layout");

/**
 * @brief Draw call submission data.
 */
struct DrawCall {
  /** Stable renderer-owned Material resource, when used. */
  MaterialHandle material_handle = INVALID_MATERIAL;
  /** Explicit low-level pipeline override for specialized render passes. */
  /** Mesh resource to draw. */
  MeshHandle mesh = INVALID_MESH;
  /** Immutable object-to-world matrix used by non-instanced draws. */
  Mat4 model_matrix = Mat4(1.0f);
  /** Material bindings and scalar parameters. */
  MaterialParameters material;
  /** Scene layer assigned to the draw. */
  LayerMask layer_mask = kDefaultLayer;
  /** Enables view-frustum rejection for this draw. */
  bool frustum_culling = true;
  /** Whether depth-only shadow passes include this draw. */
  bool casts_shadow = true;
  /** Mesh subresource selected for rendering. */
  uint32_t submesh_index = 0;
  /** Optional buffer containing per-instance data. */
  InstanceBufferHandle instance_buffer = INVALID_INSTANCE_BUFFER;
  /** Byte offset of the first instance within instance_buffer. */
  size_t instance_buffer_offset = 0;
  /** Number of instances emitted by the draw. */
  uint32_t instance_count = 1;
};

/**
 * @brief Extracted render data for one frame.
 *
 * This is deliberately plain data so it can later be produced on worker threads
 * and consumed by the renderer on the render thread.
 */
/** One immutable Gaussian instance; geometry remains renderer-owned. */
struct GaussianSplatSubmission {
  GaussianHandle asset;             ///< Shared immutable asset identity.
  Mat4 model = Mat4(1);              ///< Translation, rotation, positive uniform scale.
  LayerMask layer_mask = kDefaultLayer; ///< Visibility mask.
  uint64_t stable_id = 0;            ///< Deterministic tie order between instances.
  Vec4 tint = Vec4(1);              ///< RGB multiplier in the active blend space, plus opacity.
};

/** Frame-wide Gaussian quality and diagnostic settings. */
struct GaussianRenderSettings {
  GaussianColorMode color_mode = GaussianColorMode::EngineLinear; ///< HDR integration or trained-color reference blending.
  float filter_variance = 0.3f; ///< Added screen covariance, in pixel squared.
  float alpha_min = 1.0f / 255.0f; ///< Support cutoff.
  float alpha_max = 0.99f; ///< Maximum fragment opacity.
  float max_radius = 16384.0f; ///< Reject pathological footprints, in pixels.
  uint32_t max_sh_degree = 3; ///< Optional SH quality reduction.
  bool sort = true; ///< Disable only for order diagnostics.
};

struct RenderFrameData {
  /** Primary camera state retained for compatibility with single-view code. */
  FrameParams frame;
  /** Ambient-light settings. */
  AmbientLight ambient;
  /** Scene fog settings. */
  FogParams fog;
  /** Directional lights visible in the frame. */
  std::vector<DirectionalLight> directional_lights;
  /** Point lights visible in the frame. */
  std::vector<PointLight> point_lights;
  /** Spot lights visible in the frame. */
  std::vector<SpotLight> spot_lights;
  /** Area lights visible in the frame. */
  std::vector<AreaLight> area_lights;
  /** Forward+ light-culling settings. */
  ForwardPlusConfig forward_plus;
  /** Skybox and image-based-lighting resources. */
  RenderEnvironment environment;
  /** Camera views rendered into the frame. */
  std::vector<RenderView> views;
  /** Immutable draw submissions collected from the scene. */
  std::vector<DrawCall> draws;
  /** Immutable Gaussian instances, sorted globally per view by the renderer. */
  std::vector<GaussianSplatSubmission> gaussians;
  /** Gaussian quality settings, captured with the frame. */
  GaussianRenderSettings gaussian_settings;
  /** Linear RGBA color used when clearing the main color target. */
  Vec4 clear_color = Vec4(0.1f, 0.1f, 0.2f, 1.0f);
  /** Global switch for draw-call frustum culling. */
  bool frustum_culling_enabled = true;
  /** Typed defaults for receivers when engine-managed cascades start disabled.
   * Materials supplying their own shadow data and depth array take precedence.
   */
  TextureHandle inactive_directional_shadow_map = INVALID_TEXTURE;
  BufferHandle inactive_directional_shadow_data = INVALID_BUFFER;
};

} // namespace leisure
