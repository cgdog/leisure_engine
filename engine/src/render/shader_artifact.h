#pragma once

#include "leisure/render/shader.h"
#include "leisure/rhi/rhi_shader.h"

#include <unordered_map>

namespace leisure {
class ResourceLocator;

namespace render_detail {

/** The renderer resolves identifiers. The selected build supplies the artifact
 * provider (Slang on desktop, packaged WGSL and reflection on the Web). */
struct ShaderReflectionRequest {
  const ResourceLocator &locator;
  const std::string &resource_identifier;
  const std::string &file_path;
  const std::string &entry_point;
  RHIBackend backend;
  const std::vector<RHIShaderDefine> &defines;
};

struct ShaderReflection {
  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
};

using ShaderReflectionCache = std::unordered_map<std::string, ShaderReflection>;

/** Returns a cached reflection owned by the renderer, or nullptr on failure. */
const ShaderReflection *ReflectShaderArtifact(
    const ShaderReflectionRequest &request, ShaderReflectionCache &cache);

/** Fills the payload and artifact path for the requested stage/target. */
bool LoadShaderArtifactPayload(RHIShaderArtifact &artifact,
                               bool force_runtime_compile);

} // namespace render_detail
} // namespace leisure
