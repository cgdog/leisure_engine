#include <leisure/core/resource_locator.h>
#include "render/renderer_impl.h"
#include <leisure/rhi/rhi_shader.h>

#include "render/shader_compiler.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace leisure {
namespace {

ResourceLocator MakeShaderLocator() {
  ResourceLocator locator;
  EXPECT_TRUE(locator.Mount({
      "engine",
      std::filesystem::path(LEISURE_ENGINE_SOURCE_DIR),
      ResourceMountAccess::ReadOnly,
  }));
  EXPECT_TRUE(locator.Mount({
      "test",
      std::filesystem::path(LEISURE_ENGINE_SOURCE_DIR) / "tests" / "assets",
      ResourceMountAccess::ReadOnly,
  }));
  return locator;
}

void WriteSizedFile(const std::filesystem::path &path, size_t size,
                    char value = 'x') {
  std::ofstream file(path.string(), std::ios::binary);
  file << std::string(size, value);
}

TEST(ShaderReflectionTest, RepeatedReflectionReturnsCachedEquivalentLayout) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);
  const std::string shader_path =
      "engine://shaders/post_processing/bloom_extract.frag.slang";

  ShaderLayout first_layout;
  RHIShaderStage first_stage = RHIShaderStage::Vertex;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayout(shader_path, "main",
                                                 &first_layout, &first_stage));

  ShaderLayout second_layout;
  RHIShaderStage second_stage = RHIShaderStage::Vertex;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayout(
      shader_path, "main", &second_layout, &second_stage));

  EXPECT_EQ(first_stage, RHIShaderStage::Fragment);
  EXPECT_EQ(second_stage, first_stage);
  EXPECT_EQ(second_layout.push_constant_size, first_layout.push_constant_size);
  EXPECT_EQ(second_layout.push_constant_stage_flags,
            first_layout.push_constant_stage_flags);
  EXPECT_EQ(second_layout.descriptor_bindings.size(),
            first_layout.descriptor_bindings.size());
  ASSERT_FALSE(second_layout.descriptor_bindings.empty());
  EXPECT_EQ(second_layout.descriptor_bindings.front().name, "gSource");
}

TEST(ShaderReflectionTest, RejectsMissingEntryPoint) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);
  const std::string shader_path =
      "engine://shaders/post_processing/fullscreen.vert.slang";

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
  EXPECT_FALSE(renderer.ReflectShaderModuleLayout(shader_path, "missing_entry",
                                                  &layout, &stage));
}

TEST(ShaderArtifactCacheKeyTest, DefineOrderDoesNotChangeKey) {
  RHIShaderArtifact first;
  first.stage = RHIShaderStage::Fragment;
  first.target = RHIShaderTarget::SPIRV;
  first.source_path = "lighting.slang";
  first.entry_point = "main";
  first.defines = {
      {.name = "USE_SHADOWS", .value = "1"},
      {.name = "LIGHT_COUNT", .value = "4"},
  };

  RHIShaderArtifact second = first;
  second.defines = {
      {.name = "LIGHT_COUNT", .value = "4"},
      {.name = "USE_SHADOWS", .value = "1"},
  };

  EXPECT_EQ(BuildRHIShaderArtifactCacheKey(first),
            BuildRHIShaderArtifactCacheKey(second));
}

TEST(ShaderArtifactCacheKeyTest, DefineValuesAffectKey) {
  RHIShaderArtifact first;
  first.source_path = "lighting.slang";
  first.entry_point = "main";
  first.defines = {{.name = "LIGHT_COUNT", .value = "4"}};

  RHIShaderArtifact second = first;
  second.defines = {{.name = "LIGHT_COUNT", .value = "8"}};

  EXPECT_NE(BuildRHIShaderArtifactCacheKey(first),
            BuildRHIShaderArtifactCacheKey(second));
}

TEST(ShaderArtifactCacheKeyTest, PermutationAndDebugInfoAffectKey) {
  RHIShaderArtifact base;
  base.source_path = "material.slang";
  base.entry_point = "main";

  RHIShaderArtifact permutation = base;
  permutation.permutation_key = "SKINNED|NORMAL_MAP";

  RHIShaderArtifact debug = base;
  debug.enable_debug_info = true;

  const std::string base_key = BuildRHIShaderArtifactCacheKey(base);
  EXPECT_NE(base_key, BuildRHIShaderArtifactCacheKey(permutation));
  EXPECT_NE(base_key, BuildRHIShaderArtifactCacheKey(debug));
}

TEST(ShaderArtifactCacheKeyTest, InMemoryArtifactContentAffectsKey) {
  RHIShaderArtifact first;
  first.target = RHIShaderTarget::SPIRV;
  first.binary = {0x03u, 0x02u, 0x23u, 0x07u, 1u, 2u, 3u};
  first.source_code = "fragment main() {}";

  RHIShaderArtifact second = first;
  second.binary.back() = 4u;

  RHIShaderArtifact third = first;
  third.source_code = "fragment other() {}";

  const std::string first_key = BuildRHIShaderArtifactCacheKey(first);
  EXPECT_NE(first_key, BuildRHIShaderArtifactCacheKey(second));
  EXPECT_NE(first_key, BuildRHIShaderArtifactCacheKey(third));
}

TEST(ShaderCompilerCacheTest, BuildsStableCachePathWithNormalizedExtension) {
  const std::string cache_key = "stage=0|target=2|source=example|";

  const std::filesystem::path first =
      ShaderCompiler::BuildArtifactCachePath(cache_key, "metal");
  const std::filesystem::path second =
      ShaderCompiler::BuildArtifactCachePath(cache_key, ".metal");
  const std::filesystem::path different =
      ShaderCompiler::BuildArtifactCachePath(cache_key + "x", ".metal");

  EXPECT_EQ(first, second);
  EXPECT_NE(first, different);
  EXPECT_EQ(first.extension(), ".metal");
  EXPECT_EQ(first.parent_path().filename(), "leisure_engine_shader_artifacts");
}

TEST(ShaderCompilerCacheTest, BuildsStableCachePathFromShaderArtifact) {
  RHIShaderArtifact artifact;
  artifact.stage = RHIShaderStage::Fragment;
  artifact.target = RHIShaderTarget::MetalMSL;
  artifact.source_path = "ibl/prefilter.frag.slang";
  artifact.entry_point = "main";

  const std::filesystem::path first =
      ShaderCompiler::BuildArtifactCachePath(artifact, "metal");
  const std::filesystem::path second = ShaderCompiler::BuildArtifactCachePath(
      BuildRHIShaderArtifactCacheKey(artifact), ".metal");

  EXPECT_EQ(first, second);
  EXPECT_EQ(first.extension(), ".metal");
}

TEST(ShaderCompilerCacheTest, ChecksArtifactFreshnessAgainstSource) {
  const std::filesystem::path root = std::filesystem::temp_directory_path() /
                                     "leisure_shader_compiler_cache_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);

  const std::filesystem::path source = root / "shader.slang";
  const std::filesystem::path artifact = root / "shader.metal";
  {
    std::ofstream(source.string()) << "source";
    std::ofstream(artifact.string()) << "artifact";
  }

  const auto source_time = std::filesystem::last_write_time(source);
  std::filesystem::last_write_time(artifact,
                                   source_time + std::chrono::seconds(1));
  EXPECT_TRUE(ShaderCompiler::IsCachedArtifactCurrent(source, artifact));

  std::filesystem::last_write_time(artifact,
                                   source_time - std::chrono::seconds(1));
  EXPECT_FALSE(ShaderCompiler::IsCachedArtifactCurrent(source, artifact));
  EXPECT_FALSE(
      ShaderCompiler::IsCachedArtifactCurrent(source, root / "missing.metal"));

  std::filesystem::remove_all(root);
}

TEST(ShaderCompilerCacheTest, ChecksArtifactFreshnessAgainstIncludes) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_shader_compiler_include_cache_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "shared");

  const std::filesystem::path source = root / "shader.slang";
  const std::filesystem::path shared = root / "shared" / "common.slang";
  const std::filesystem::path nested = root / "nested.slang";
  const std::filesystem::path artifact = root / "shader.spv";
  {
    std::ofstream(source.string())
        << "#include \"shared/common.slang\"\n"
        << "float4 main() : SV_Target { return SharedColor(); }\n";
    std::ofstream(shared.string())
        << "#include \"../nested.slang\"\n"
        << "float4 SharedColor() { return NestedColor(); }\n";
    std::ofstream(nested.string())
        << "float4 NestedColor() { return 1.xxxx; }\n";
    std::ofstream(artifact.string()) << "artifact";
  }

  const auto source_time = std::filesystem::last_write_time(source);
  std::filesystem::last_write_time(shared,
                                   source_time + std::chrono::seconds(1));
  std::filesystem::last_write_time(nested,
                                   source_time + std::chrono::seconds(2));
  std::filesystem::last_write_time(artifact,
                                   source_time + std::chrono::seconds(3));

  const std::vector<std::filesystem::path> dependencies =
      ShaderCompiler::CollectSourceDependencies(source);
  ASSERT_EQ(dependencies.size(), 2u);
  EXPECT_EQ(dependencies[0].filename(), "common.slang");
  EXPECT_EQ(dependencies[1].filename(), "nested.slang");
  EXPECT_TRUE(ShaderCompiler::IsCachedArtifactCurrent(source, artifact));

  std::filesystem::last_write_time(nested,
                                   source_time + std::chrono::seconds(4));
  EXPECT_FALSE(ShaderCompiler::IsCachedArtifactCurrent(source, artifact));

  std::filesystem::remove_all(root);
}

TEST(ShaderCompilerCacheTest,
     RejectsCurrentArtifactWhenQuotedIncludeIsMissing) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_shader_compiler_missing_include_cache_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);

  const std::filesystem::path source = root / "shader.slang";
  const std::filesystem::path artifact = root / "shader.spv";
  {
    std::ofstream(source.string())
        << "#include \"missing_common.slang\"\n"
        << "float4 main() : SV_Target { return 1.xxxx; }\n";
    std::ofstream(artifact.string()) << "artifact";
  }

  const auto source_time = std::filesystem::last_write_time(source);
  std::filesystem::last_write_time(artifact,
                                   source_time + std::chrono::seconds(1));

  EXPECT_FALSE(ShaderCompiler::IsCachedArtifactCurrent(source, artifact));

  std::filesystem::remove_all(root);
}

TEST(ShaderCompilerCacheTest, CleanupRemovesArtifactsOlderThanMaxAge) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_shader_compiler_age_cleanup_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);

  const std::filesystem::path old_artifact = root / "old.metal";
  const std::filesystem::path recent_artifact = root / "recent.spv";
  WriteSizedFile(old_artifact, 7);
  WriteSizedFile(recent_artifact, 5);

  const auto now = std::filesystem::file_time_type::clock::now();
  std::filesystem::last_write_time(old_artifact, now - std::chrono::hours(48));
  std::filesystem::last_write_time(recent_artifact, now);

  ShaderArtifactCacheCleanupOptions options;
  options.max_age = std::chrono::hours(24);
  options.max_total_bytes = 1024;

  const ShaderArtifactCacheCleanupResult result =
      ShaderCompiler::CleanupArtifactCache(root, options);

  EXPECT_EQ(result.scanned_files, 2u);
  EXPECT_EQ(result.removed_files, 1u);
  EXPECT_EQ(result.removed_bytes, 7u);
  EXPECT_FALSE(std::filesystem::exists(old_artifact));
  EXPECT_TRUE(std::filesystem::exists(recent_artifact));

  std::filesystem::remove_all(root);
}

TEST(ShaderCompilerCacheTest, CleanupTrimsOldestArtifactsWhenOverByteLimit) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_shader_compiler_size_cleanup_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);

  const std::filesystem::path oldest = root / "oldest.spv";
  const std::filesystem::path middle = root / "middle.metal";
  const std::filesystem::path newest = root / "newest.spv";
  WriteSizedFile(oldest, 5);
  WriteSizedFile(middle, 5);
  WriteSizedFile(newest, 5);

  const auto now = std::filesystem::file_time_type::clock::now();
  std::filesystem::last_write_time(oldest, now - std::chrono::seconds(3));
  std::filesystem::last_write_time(middle, now - std::chrono::seconds(2));
  std::filesystem::last_write_time(newest, now - std::chrono::seconds(1));

  ShaderArtifactCacheCleanupOptions options;
  options.max_age = std::chrono::hours(24);
  options.max_total_bytes = 10;

  const ShaderArtifactCacheCleanupResult result =
      ShaderCompiler::CleanupArtifactCache(root, options);

  EXPECT_EQ(result.scanned_files, 3u);
  EXPECT_EQ(result.scanned_bytes, 15u);
  EXPECT_EQ(result.removed_files, 1u);
  EXPECT_EQ(result.removed_bytes, 5u);
  EXPECT_FALSE(std::filesystem::exists(oldest));
  EXPECT_TRUE(std::filesystem::exists(middle));
  EXPECT_TRUE(std::filesystem::exists(newest));

  std::filesystem::remove_all(root);
}

TEST(ShaderCompilerArgumentsTest, BuildsMetalArgumentsWithDefinesAndDebug) {
  ShaderCompileOptions options;
  options.enable_debug_info = true;
  options.defines = {
      {.name = "USE_SHADOWS", .value = "1"},
      {.name = "ALPHA_TEST", .value = ""},
  };

  const auto build_result = ShaderCompiler::BuildSlangCompileArguments(
          "shader.slang", RHIShaderTarget::MetalMSL, "main", "shader.metal",
          options);
  ASSERT_TRUE(build_result) << build_result.message;
  const std::vector<std::string>& arguments = build_result.value;

  EXPECT_NE(std::find(arguments.begin(), arguments.end(), "-target"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(), "metal"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(), "-g"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(),
                      "-DLE_SHADER_TARGET_METAL=1"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(),
                      "-DLE_SHADER_TARGET_VULKAN=0"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(), "-DALPHA_TEST"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(), "-DUSE_SHADOWS=1"),
            arguments.end());
  ASSERT_GE(arguments.size(), 2u);
  EXPECT_EQ(arguments[arguments.size() - 2], "-o");
  EXPECT_EQ(arguments.back(), "shader.metal");
}

TEST(ShaderCompilerArgumentsTest, SortsUserDefinesForStableArguments) {
  ShaderCompileOptions options;
  options.defines = {
      {.name = "Z_DEFINE", .value = "1"},
      {.name = "A_DEFINE", .value = "1"},
  };

  const auto build_result = ShaderCompiler::BuildSlangCompileArguments(
                                                 "shader.slang",
                                                 RHIShaderTarget::SPIRV, "main",
                                                 "shader.spv", options);
  ASSERT_TRUE(build_result) << build_result.message;
  const std::vector<std::string>& arguments = build_result.value;

  const auto a_define =
      std::find(arguments.begin(), arguments.end(), "-DA_DEFINE=1");
  const auto z_define =
      std::find(arguments.begin(), arguments.end(), "-DZ_DEFINE=1");

  ASSERT_NE(a_define, arguments.end());
  ASSERT_NE(z_define, arguments.end());
  EXPECT_LT(std::distance(arguments.begin(), a_define),
            std::distance(arguments.begin(), z_define));
  EXPECT_EQ(std::find(arguments.begin(), arguments.end(),
                      "-DLE_SHADER_TARGET_METAL=1"),
            arguments.end());
}

TEST(ShaderCompilerArgumentsTest, RejectsUnknownTargetWithExplicitError) {
  const auto result = ShaderCompiler::BuildSlangCompileArguments(
      "shader.slang", RHIShaderTarget::Unknown, "main", "shader.bin");

  EXPECT_FALSE(result);
  EXPECT_EQ(result.error, ShaderCompilerError::InvalidTarget);
  EXPECT_FALSE(result.message.empty());
  EXPECT_TRUE(result.value.empty());
}

TEST(ShaderReflectionTest, BuiltinPBRLayoutFitsCommonVulkanPushConstantLimit) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);

  const std::string shader_path = "engine://shaders/pbr.frag.slang";
  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayout(shader_path, "main", &layout,
                                                 &stage));
  EXPECT_EQ(stage, RHIShaderStage::Fragment);
  EXPECT_EQ(layout.push_constant_size, 256u);
}

TEST(ShaderReflectionTest, PreservesSeparateDXILTextureAndSamplerRegisters) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
      "engine://shaders/pbr.frag.slang", "main", RHIBackend::D3D12,
      &layout, &stage));

  ASSERT_EQ(stage, RHIShaderStage::Fragment);
  const auto reflected = std::find_if(
      layout.descriptor_bindings.begin(), layout.descriptor_bindings.end(),
      [](const ShaderDescriptorBinding &binding) {
        return binding.name == "gAlbedoMap";
      });
  ASSERT_NE(reflected, layout.descriptor_bindings.end());
  const auto &binding = *reflected;
  EXPECT_EQ(binding.descriptor_type,
            RHIDescriptorType::CombinedImageSampler);
  EXPECT_EQ(binding.binding, 0u);
  EXPECT_EQ(binding.sampler_binding, 0u);
}

TEST(ShaderReflectionTest, ReflectsCombinedDXILSamplerAsOneDescriptor) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
      "engine://shaders/post_processing/present.frag.slang", "main",
      RHIBackend::D3D12, &layout, &stage));

  ASSERT_EQ(stage, RHIShaderStage::Fragment);
  ASSERT_EQ(layout.descriptor_bindings.size(), 1u);
  const ShaderDescriptorBinding &binding = layout.descriptor_bindings.front();
  EXPECT_EQ(binding.name, "gSource");
  EXPECT_EQ(binding.descriptor_type,
            RHIDescriptorType::CombinedImageSampler);
  EXPECT_EQ(binding.binding, 0u);
  EXPECT_EQ(binding.sampler_binding, 0u);
}

TEST(ShaderReflectionTest, ClassifiesDXILUnorderedAccessAsWritableStorage) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
      "test://shaders/conformance/compute_write.comp.slang", "main",
      RHIBackend::D3D12, &layout, &stage));

  ASSERT_EQ(stage, RHIShaderStage::Compute);
  const auto reflected = std::find_if(
      layout.descriptor_bindings.begin(), layout.descriptor_bindings.end(),
      [](const ShaderDescriptorBinding &binding) {
        return binding.name == "gValues";
      });
  ASSERT_NE(reflected, layout.descriptor_bindings.end());
  EXPECT_EQ(reflected->binding, 0u);
  EXPECT_EQ(reflected->descriptor_type,
            RHIDescriptorType::ReadWriteStorageBuffer);
}

TEST(ShaderReflectionTest, KeepsDXILFrameCBVAwayFromTransientDataRegister) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
      "engine://shaders/deferred_lighting.frag.slang", "main",
      RHIBackend::D3D12, &layout, &stage));

  ASSERT_EQ(stage, RHIShaderStage::Fragment);
  ASSERT_GT(layout.push_constant_size, 0u);
  EXPECT_EQ(layout.fragment_push_constant_binding, 0u);
  const auto frame = std::find_if(
      layout.descriptor_bindings.begin(), layout.descriptor_bindings.end(),
      [](const ShaderDescriptorBinding &binding) {
        return binding.name == "gForwardPlusFrame";
      });
  ASSERT_NE(frame, layout.descriptor_bindings.end());
  EXPECT_EQ(frame->descriptor_type, RHIDescriptorType::UniformBuffer);
  EXPECT_EQ(frame->binding, 11u);
  EXPECT_NE(frame->binding, layout.fragment_push_constant_binding);
}

TEST(ShaderReflectionTest, UsesMetalBufferSlotForSkinnedPalette) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Fragment;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
      "engine://shaders/pbr.vert.slang", "main", RHIBackend::Metal, &layout,
      &stage));

  ASSERT_EQ(stage, RHIShaderStage::Vertex);
  const auto palette = std::find_if(layout.descriptor_bindings.begin(),
                                    layout.descriptor_bindings.end(),
                                    [](const ShaderDescriptorBinding &binding) {
                                      return binding.name == "gJointMatrices";
                                    });
  ASSERT_NE(palette, layout.descriptor_bindings.end());
  EXPECT_EQ(palette->descriptor_type, RHIDescriptorType::ReadOnlyStorageBuffer);
  EXPECT_EQ(palette->set, 0u);
  EXPECT_EQ(palette->binding, 8u);
}

TEST(ShaderReflectionTest, KeepsMetalTextureInShaderResourceNamespace) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
      "engine://shaders/pbr.frag.slang", "main", RHIBackend::Metal, &layout,
      &stage));

  ASSERT_EQ(stage, RHIShaderStage::Fragment);
  const auto albedo = std::find_if(layout.descriptor_bindings.begin(),
                                   layout.descriptor_bindings.end(),
                                   [](const ShaderDescriptorBinding &binding) {
                                     return binding.name == "gAlbedoMap";
                                   });
  ASSERT_NE(albedo, layout.descriptor_bindings.end());
  EXPECT_EQ(albedo->descriptor_type, RHIDescriptorType::CombinedImageSampler);
  EXPECT_EQ(albedo->binding, 0u);
}

TEST(ShaderReflectionTest, UsesMetalBufferSlotForWritableStorage) {
  const ResourceLocator locator = MakeShaderLocator();
  Renderer renderer(locator);

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Fragment;
  ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
      "test://shaders/conformance/compute_write.comp.slang", "main",
      RHIBackend::Metal, &layout, &stage));

  ASSERT_EQ(stage, RHIShaderStage::Compute);
  const auto values = std::find_if(layout.descriptor_bindings.begin(),
                                   layout.descriptor_bindings.end(),
                                   [](const ShaderDescriptorBinding &binding) {
                                     return binding.name == "gValues";
                                   });
  ASSERT_NE(values, layout.descriptor_bindings.end());
  EXPECT_EQ(values->descriptor_type, RHIDescriptorType::ReadWriteStorageBuffer);
  EXPECT_EQ(values->set, 0u);
  EXPECT_EQ(values->binding, 0u);
}

TEST(ShaderCompilerArgumentsTest, BuildsDXILArgumentsWithShaderModel) {
  const auto build_result = ShaderCompiler::BuildSlangCompileArguments(
          "shader.slang", RHIShaderTarget::DXIL, "main", "shader.dxil");
  ASSERT_TRUE(build_result) << build_result.message;
  const std::vector<std::string>& arguments = build_result.value;

  EXPECT_NE(std::find(arguments.begin(), arguments.end(), "dxil"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(), "sm_6_0"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(),
                      "-matrix-layout-column-major"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(),
                      "-DLE_SHADER_TARGET_D3D12=1"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(),
                      "-DLE_SHADER_TARGET_VULKAN=0"),
            arguments.end());
  EXPECT_NE(std::find(arguments.begin(), arguments.end(),
                      "-DLE_SHADER_TARGET_METAL=0"),
            arguments.end());
}

TEST(ShaderCompilerArgumentsTest, MakesMatrixLayoutExplicitForSPIRV) {
  const auto build_result = ShaderCompiler::BuildSlangCompileArguments(
          "shader.slang", RHIShaderTarget::SPIRV, "main", "shader.spv");
  ASSERT_TRUE(build_result) << build_result.message;
  const std::vector<std::string>& arguments = build_result.value;

  EXPECT_NE(std::find(arguments.begin(), arguments.end(),
                      "-matrix-layout-column-major"),
            arguments.end());
}

TEST(ShaderCompilerInProcessTest, GeneratesDxilAndSpirvInMemory) {
  const std::filesystem::path shader =
      std::filesystem::path(LEISURE_ENGINE_SOURCE_DIR) / "shaders" /
      "simple_color.frag.slang";

  const auto dxil = ShaderCompiler::CompileSlangToBinary(
      shader.string(), RHIShaderTarget::DXIL, "main");
  ASSERT_TRUE(dxil) << dxil.message;
  ASSERT_GE(dxil.value.size(), 4u);
  EXPECT_EQ(dxil.value[0], static_cast<uint8_t>('D'));
  EXPECT_EQ(dxil.value[1], static_cast<uint8_t>('X'));
  EXPECT_EQ(dxil.value[2], static_cast<uint8_t>('B'));
  EXPECT_EQ(dxil.value[3], static_cast<uint8_t>('C'));

  const auto spirv = ShaderCompiler::CompileSlangToBinary(
      shader.string(), RHIShaderTarget::SPIRV, "main");
  ASSERT_TRUE(spirv) << spirv.message;
  ASSERT_GE(spirv.value.size(), 4u);
  EXPECT_EQ(spirv.value[0], 0x03u);
  EXPECT_EQ(spirv.value[1], 0x02u);
  EXPECT_EQ(spirv.value[2], 0x23u);
  EXPECT_EQ(spirv.value[3], 0x07u);
}

TEST(ShaderCompilerTest, SkinnedPbrVertexPreservesMetalPaletteSlot) {
  const auto shader = std::filesystem::path(LEISURE_ENGINE_SOURCE_DIR) /
                      "shaders" / "pbr.vert.slang";
  const auto msl = ShaderCompiler::CompileSlangToMSL(shader.string(), "main");
  ASSERT_TRUE(msl) << msl.message;
  EXPECT_NE(msl.value.find("[[buffer(8)]]"), std::string::npos);
  EXPECT_NE(msl.value.find("[[attribute(5)]]"), std::string::npos);
  EXPECT_NE(msl.value.find("[[attribute(6)]]"), std::string::npos);
}

} // namespace
} // namespace leisure
