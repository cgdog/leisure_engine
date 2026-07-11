#pragma once

#include <cstdint>
#include <string>

#include "leisure/render/frame_pipeline.h"
#include "leisure/render/handles.h"
#include "leisure/render/material.h"

namespace leisure {

class IRenderer;
class RenderGraph;
struct RenderFrameData;

/** Built-in G-buffer geometry and fullscreen deferred-lighting pipeline. */
class DeferredRendering {
public:
  /** Creates an uninitialized deferred renderer. */
  DeferredRendering() = default;
  /** Releases owned render textures, shaders, and pipelines. */
  ~DeferredRendering();

  /** Loads built-in `engine://` shaders and creates deferred pipelines.
   */
  bool Initialize(IRenderer *renderer);
  /** Releases all renderer resources. */
  void Cleanup();

  /** Enables or bypasses deferred passes. */
  void SetEnabled(bool enabled) { enabled_ = enabled; }
  /** Returns whether deferred passes are enabled. */
  bool IsEnabled() const { return enabled_; }

  /** Returns the Shader applications use for G-buffer geometry. */
  ShaderHandle GetGeometryShader() const { return geometry_shader_; }

  /** Returns mutable fullscreen-lighting material parameters. */
  PassParameters &LightingParameters() { return lighting_parameters_; }
  /** Returns fullscreen-lighting material parameters. */
  const PassParameters &LightingParameters() const {
    return lighting_parameters_;
  }

  /** Adds geometry and lighting passes and returns logical scene outputs.
   */
  SceneRenderGraphOutputs
  AddRenderGraphPasses(RenderGraph &graph, uint32_t image_index,
                       const RenderFrameData &frame_data);

private:
  IRenderer *renderer_ = nullptr;
  bool enabled_ = true;

  ShaderModuleHandle fullscreen_vertex_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle lighting_fragment_ = INVALID_SHADER_MODULE;

  ShaderHandle geometry_shader_ = INVALID_SHADER;
  TechniqueHandle lighting_pipeline_ = INVALID_TECHNIQUE;
  PassParameters lighting_parameters_;
};

} // namespace leisure
