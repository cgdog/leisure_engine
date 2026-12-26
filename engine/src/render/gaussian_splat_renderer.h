#pragma once
#include "leisure/core/gaussian_asset.h"
#include "leisure/render/frame_pipeline.h"
#include "leisure/render/renderer.h"

namespace leisure {
class Renderer;
class GaussianSplatRenderer {
public:
  explicit GaussianSplatRenderer(Renderer &renderer) : renderer_(renderer) {}
  ~GaussianSplatRenderer();
  GaussianHandle Create(const GaussianAssetData &data);
  void Destroy(GaussianHandle handle);
  SceneRenderGraphOutputs AddPasses(RenderGraph &graph, uint32_t image_index,
                                    const RenderFrameData &frame,
                                    SceneRenderGraphOutputs inputs,
                                    uint32_t width, uint32_t height);

private:
  struct Chunk {
    BufferHandle geometry, sh;
    uint32_t count = 0;
  };
  struct Asset {
    uint32_t generation = 1;
    bool live = false;
    uint32_t count = 0, degree = 0, stride = 0;
    Mat3 basis = Mat3(1);
    std::vector<Chunk> chunks;
  };
  bool Initialize();
  void CleanupPipelines();
  RenderGraphBufferView Scan(RenderGraph &graph, RenderGraphBufferView input,
                             uint32_t count);
  RenderGraphTextureView Transfer(RenderGraph &graph, uint32_t image_index,
                                  RenderGraphTextureView input, bool encode,
                                  uint32_t width, uint32_t height);
  bool Raster(const RenderGraphContext &context, TextureHandle color,
              TextureHandle depth, BufferHandle projected, BufferHandle keys,
              uint32_t count, Vec4 viewport);
  struct GaussianProjection {
    RenderGraphBufferView projected, keys;
    uint32_t count = 0;
    Vec4 viewport;
  };
  bool AddProjectionPass(RenderGraph &graph, uint32_t image_index,
                         const RenderFrameData &frame,
                         const std::vector<GaussianSplatSubmission> &submissions,
                         const RenderView &view, bool reference,
                         uint32_t width, uint32_t height,
                         GaussianProjection *out);
  RenderGraphBufferView SortGaussianKeys(RenderGraph &graph,
                                           RenderGraphBufferView keys,
                                           uint32_t count, uint32_t groups,
                                           bool sort_enabled);
  Renderer &renderer_;
  std::vector<Asset> assets_;
  std::vector<ShaderModuleHandle> shaders_;
  TechniqueHandle project_, histogram_, scan_, scan_add_, scatter_, raster_;
  TechniqueHandle transfer_;
};
} // namespace leisure
