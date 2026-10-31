#include <leisure/core/resource_locator.h>
#include <leisure/render/shader_asset.h>

#include "core/utf8_path.h"
#include "render/renderer_impl.h"
#include "render/shader_compiler.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace leisure {
namespace {

namespace fs = std::filesystem;

std::string Utf8(std::u8string_view value) {
  return std::string(value.begin(), value.end());
}

// Native paths deliberately originate from char8_t strings, not an ANSI path
// constructor. Every directory level and file used below exists on disk.
constexpr std::u8string_view kAsset = u8"着色器/主材质 🌍.leshader";
constexpr std::u8string_view kVertex = u8"着色器/阶段 🔭/顶点.vert.slang";
constexpr std::u8string_view kFragment = u8"着色器/阶段 🔭/表面.frag.slang";
constexpr std::u8string_view kInclude = u8"着色器/共享 🌠/颜色.slangh";
constexpr std::u8string_view kNested =
    u8"着色器/共享 🌠/子目录 🧪/数值.slangh";

class ShaderUnicodePathTest : public ::testing::Test {
protected:
  void SetUp() override {
    static std::atomic<unsigned> sequence{0};
    temp_ = fs::temp_directory_path();
    owned_root_ = temp_ / ("leisure_shader_unicode_" + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
        std::to_string(sequence.fetch_add(1)));
    std::error_code error;
    owns_root_ = fs::create_directory(owned_root_, error);
    ASSERT_TRUE(owns_root_) << error.message();
    root_ = owned_root_ / fs::path(u8"安装路径 中文 🌍");
    ASSERT_TRUE(fs::create_directory(root_, error)) << error.message();
    ASSERT_TRUE(locator_.Mount({"game", root_, ResourceMountAccess::ReadOnly}));

    ASSERT_TRUE(Write(kVertex, R"slang(
struct VSInput { float3 position : POSITION; };
struct VSOutput { float4 position : SV_Position; };
[shader("vertex")]
VSOutput main(VSInput input) {
  VSOutput output;
  output.position = float4(input.position, 1.0);
  return output;
}
)slang"));
    ASSERT_TRUE(Write(kFragment, Utf8(u8R"slang(
#include "../共享 🌠/颜色.slangh"
[[vk::push_constant]]
cbuffer PushConstants { float4 tint; };
[shader("fragment")]
float4 main() : SV_Target0 { return SharedColor() * tint; }
)slang")));
    ASSERT_TRUE(Write(kInclude, Utf8(u8R"slang(
#include "./子目录 🧪/数值.slangh"
float4 SharedColor() { return NestedColor(); }
)slang")));
    ASSERT_TRUE(Write(kNested,
        "float4 NestedColor() { return float4(1, 0, 0, 1); }\n"));
    ASSERT_TRUE(Write(kAsset, Utf8(u8R"json({
  "name": "测试/星球 🌍",
  "properties": {"tint": {"type": "vector4", "default": [1, 1, 1, 1]}},
  "passes": [{
    "name": "Forward", "type": "Forward",
    "vertex": {"source": "./阶段 🔭/顶点.vert.slang"},
    "fragment": {"source": "./阶段 🔭/../阶段 🔭/表面.frag.slang"}
  }]
})json")));
  }

  void TearDown() override {
    // Only remove the fresh, direct temp child created by this fixture.
    if (!owns_root_) return;
    std::error_code error;
    const bool parent_is_temp = fs::equivalent(owned_root_.parent_path(), temp_, error);
    ASSERT_FALSE(error) << error.message();
    ASSERT_TRUE(parent_is_temp);
    fs::remove_all(owned_root_, error);
    EXPECT_FALSE(error) << error.message();
  }

  fs::path Path(std::u8string_view relative) const {
    return root_ / fs::path(std::u8string(relative));
  }

  static std::string Identifier(std::u8string_view relative) {
    return "game://" + Utf8(relative);
  }

  bool Write(std::u8string_view relative, std::string_view text) const {
    const fs::path path = Path(relative);
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (error) return false;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    return !file.fail();
  }

  void ExpectNativeBytes(const fs::path& path,
                         const std::vector<uint8_t>& expected) const {
    std::ifstream file(path, std::ios::binary);
    ASSERT_TRUE(file.good());
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file),
                                     std::istreambuf_iterator<char>()};
    EXPECT_EQ(bytes, expected);
  }

  void SetSourceTimes(fs::file_time_type time) const {
    for (const auto relative : {kVertex, kFragment, kInclude, kNested}) {
      std::error_code error;
      fs::last_write_time(Path(relative), time, error);
      ASSERT_FALSE(error) << error.message();
    }
  }

  fs::path temp_;
  fs::path owned_root_;
  fs::path root_;
  bool owns_root_ = false;
  ResourceLocator locator_;
};

TEST_F(ShaderUnicodePathTest, PreservesRelativeStageAndDependencyIdentifiers) {
  const auto asset = LoadShaderAsset(locator_, Identifier(kAsset));
  ASSERT_TRUE(asset) << asset.message;
  EXPECT_EQ(asset.identifier, Identifier(kAsset));
  EXPECT_EQ(asset.desc.name, Utf8(u8"测试/星球 🌍"));
  ASSERT_EQ(asset.desc.passes.size(), 1u);
  EXPECT_EQ(asset.desc.passes[0].vertex.resource_identifier, Identifier(kVertex));
  EXPECT_EQ(asset.desc.passes[0].fragment.resource_identifier,
            Identifier(kFragment));
  const auto location = locator_.Resolve(
      asset.desc.passes[0].fragment.resource_identifier);
  ASSERT_TRUE(location.IsValid());
  ASSERT_TRUE(location.exists);
  EXPECT_TRUE(fs::equivalent(location.physical_path, Path(kFragment)));

  const auto graph = ValidateShaderSourceDependencies(locator_, Identifier(kFragment));
  ASSERT_TRUE(graph) << graph.message;
  std::vector<std::string> expected = {Identifier(kInclude), Identifier(kNested)};
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(graph.dependencies, expected);
  const auto native_graph = ShaderCompiler::CollectSourceDependencies(Path(kFragment));
  ASSERT_EQ(native_graph.size(), 2u);
  EXPECT_TRUE(fs::equivalent(native_graph[0], Path(kInclude)));
  EXPECT_TRUE(fs::equivalent(native_graph[1], Path(kNested)));
}

TEST_F(ShaderUnicodePathTest, ReflectsMountedSourcesAndNestedIncludesWithoutDevice) {
  Renderer renderer(locator_);
  for (const RHIBackend backend : {RHIBackend::D3D12, RHIBackend::Vulkan}) {
    SCOPED_TRACE(static_cast<int>(backend));
    ShaderLayout first;
    RHIShaderStage stage = RHIShaderStage::Vertex;
    ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
        Identifier(kFragment), "main", backend, &first, &stage));
    EXPECT_EQ(stage, RHIShaderStage::Fragment);
    EXPECT_EQ(first.push_constant_size, 16u);
    ASSERT_EQ(first.push_constant_properties.size(), 1u);
    EXPECT_EQ(first.push_constant_properties[0].name, "tint");
    EXPECT_EQ(first.push_constant_properties[0].type, ShaderPropertyType::Vector4);

    ShaderLayout repeated;
    ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
        Identifier(kFragment), "main", backend, &repeated, &stage));
    EXPECT_EQ(repeated.push_constant_size, first.push_constant_size);
    ASSERT_EQ(repeated.push_constant_properties.size(), 1u);
    EXPECT_EQ(repeated.push_constant_properties[0].name, "tint");
  }
}

TEST_F(ShaderUnicodePathTest, MissingUnicodeFilesKeepUsefulUtf8Diagnostics) {
  std::error_code error;
  ASSERT_TRUE(fs::remove(Path(kNested), error)) << error.message();
  const auto graph = ValidateShaderSourceDependencies(locator_, Identifier(kFragment));
  EXPECT_FALSE(graph);
  EXPECT_EQ(graph.error, ShaderAssetError::InvalidReference);
  EXPECT_NE(graph.message.find(Identifier(kNested)), std::string::npos);
  const auto binary = ShaderCompiler::ReadBinaryFile(PathToUtf8(Path(kNested)));
  EXPECT_FALSE(binary);
  EXPECT_EQ(binary.error, ShaderCompilerError::ArtifactReadFailed);
  EXPECT_NE(binary.message.find(Utf8(u8"子目录 🧪")), std::string::npos);
  EXPECT_NE(binary.message.find(Utf8(u8"数值.slangh")), std::string::npos);
}

class ShaderUnicodeReflectionTest
    : public ShaderUnicodePathTest,
      public ::testing::WithParamInterface<RHIBackend> {
protected:
  bool Reflect(Renderer& renderer, std::u8string_view path,
               ShaderLayout* layout) const {
    RHIShaderStage stage = RHIShaderStage::Vertex;
    const bool result = renderer.ReflectShaderModuleLayoutForBackend(
        Identifier(path), "main", GetParam(), layout, &stage);
    if (result) EXPECT_EQ(stage, RHIShaderStage::Fragment);
    return result;
  }

  void ExpectFields(const ShaderLayout& layout,
                    const std::vector<std::string>& names) const {
    EXPECT_EQ(layout.push_constant_size, names.size() * 16u);
    ASSERT_EQ(layout.push_constant_properties.size(), names.size());
    for (size_t i = 0; i < names.size(); ++i) {
      EXPECT_EQ(layout.push_constant_properties[i].name, names[i]);
      EXPECT_EQ(layout.push_constant_properties[i].type,
                ShaderPropertyType::Vector4);
      EXPECT_EQ(layout.push_constant_properties[i].offset, i * 16u);
    }
  }
};

TEST_P(ShaderUnicodeReflectionTest,
       IncludeLayoutChangesRefreshSameRendererAndSharedSession) {
  constexpr std::u8string_view source = u8"热更新 🌍/主阶段.frag.slang";
  constexpr std::u8string_view second = u8"热更新 🌍/另一阶段.frag.slang";
  constexpr std::u8string_view later = u8"热更新 🌍/后来阶段.frag.slang";
  constexpr std::u8string_view include = u8"热更新 🌍/共享 🧪/布局.slangh";
  const std::string source_text = Utf8(u8R"slang(
#include "./共享 🧪/布局.slangh"
[shader("fragment")]
float4 main() : SV_Target0 { return CurrentColor(); }
)slang");
  const std::string small_layout = R"slang(
[[vk::push_constant]]
cbuffer PushConstants { float4 primaryColor; };
float4 CurrentColor() { return primaryColor; }
)slang";
  const std::string large_layout = R"slang(
[[vk::push_constant]]
cbuffer PushConstants { float4 primaryColor; float4 addedColor; };
float4 CurrentColor() { return primaryColor + addedColor; }
)slang";
  ASSERT_TRUE(Write(source, source_text));
  ASSERT_TRUE(Write(second, source_text));
  ASSERT_TRUE(Write(include, small_layout));
  const auto main_time = fs::last_write_time(Path(source));
  const auto main_size = fs::file_size(Path(source));
  const auto include_time = fs::last_write_time(Path(include));

  Renderer renderer(locator_);
  ShaderLayout initial;
  ASSERT_TRUE(Reflect(renderer, source, &initial));
  ExpectFields(initial, {"primaryColor"});
  ShaderLayout another;
  ASSERT_TRUE(Reflect(renderer, second, &another));
  ExpectFields(another, {"primaryColor"});

  // Neither a top-level mtime/size cache nor an include-mtime-only cache may
  // mask changes to the layout delivered by the dependency's actual contents.
  ASSERT_TRUE(Write(include, large_layout));
  fs::last_write_time(Path(include), include_time);
  EXPECT_EQ(fs::last_write_time(Path(source)), main_time);
  EXPECT_EQ(fs::file_size(Path(source)), main_size);
  ShaderLayout changed;
  ASSERT_TRUE(Reflect(renderer, source, &changed));
  ExpectFields(changed, {"primaryColor", "addedColor"});

  // A new stage in the same search directory exercises the shared Slang
  // session after it has already loaded the old version of this include.
  ASSERT_TRUE(Write(later, source_text));
  ShaderLayout fresh_stage;
  ASSERT_TRUE(Reflect(renderer, later, &fresh_stage));
  ExpectFields(fresh_stage, {"primaryColor", "addedColor"});

  std::error_code error;
  ASSERT_TRUE(fs::remove(Path(include), error)) << error.message();
  ShaderLayout missing;
  EXPECT_FALSE(Reflect(renderer, source, &missing));
  ASSERT_TRUE(Write(include, large_layout));
  fs::last_write_time(Path(include), include_time);
  ShaderLayout restored;
  ASSERT_TRUE(Reflect(renderer, source, &restored));
  ExpectFields(restored, {"primaryColor", "addedColor"});
}

TEST_P(ShaderUnicodeReflectionTest,
       SourceContentChangesRefreshEvenWhenSizeAndTimestampAreRestored) {
  constexpr std::u8string_view source = u8"热更新 🌍/等长阶段.frag.slang";
  const std::string before = R"slang(
[[vk::push_constant]]
cbuffer PushConstants { float4 tint; };
[shader("fragment")]
float4 main() : SV_Target0 { return tint; }
)slang";
  const std::string after = R"slang(
[[vk::push_constant]]
cbuffer PushConstants { float4 glow; };
[shader("fragment")]
float4 main() : SV_Target0 { return glow; }
)slang";
  ASSERT_EQ(before.size(), after.size());
  ASSERT_TRUE(Write(source, before));
  const auto original_time = fs::last_write_time(Path(source));
  const auto original_size = fs::file_size(Path(source));
  Renderer renderer(locator_);
  ShaderLayout initial;
  ASSERT_TRUE(Reflect(renderer, source, &initial));
  ExpectFields(initial, {"tint"});

  ASSERT_TRUE(Write(source, after));
  fs::last_write_time(Path(source), original_time);
  EXPECT_EQ(fs::last_write_time(Path(source)), original_time);
  EXPECT_EQ(fs::file_size(Path(source)), original_size);
  ShaderLayout changed;
  ASSERT_TRUE(Reflect(renderer, source, &changed));
  ExpectFields(changed, {"glow"});
}

INSTANTIATE_TEST_SUITE_P(
    OfflineReflection, ShaderUnicodeReflectionTest,
    ::testing::Values(RHIBackend::D3D12, RHIBackend::Vulkan),
    [](const ::testing::TestParamInfo<RHIBackend>& info) {
      return info.param == RHIBackend::D3D12 ? "D3D12" : "Vulkan";
    });

class ShaderUnicodeBinaryTest : public ShaderUnicodePathTest,
                                public ::testing::WithParamInterface<RHIShaderTarget> {
protected:
  fs::path ArtifactPath() const {
    return Path(GetParam() == RHIShaderTarget::DXIL
                    ? u8"编译缓存 🗃/产物 🌍.dxil"
                    : u8"编译缓存 🗃/产物 🌍.spv");
  }

  ShaderCompilerResult<std::vector<uint8_t>> Compile() const {
    return ShaderCompiler::CompileSlangToBinary(
        PathToUtf8(Path(kFragment)), GetParam(), "main", PathToUtf8(ArtifactPath()));
  }

  void ExpectMagic(const std::vector<uint8_t>& binary) const {
    ASSERT_GE(binary.size(), 4u);
    const std::vector<uint8_t> magic(binary.begin(), binary.begin() + 4);
    if (GetParam() == RHIShaderTarget::DXIL) {
      EXPECT_EQ(magic, (std::vector<uint8_t>{'D', 'X', 'B', 'C'}));
    } else {
      EXPECT_EQ(magic, (std::vector<uint8_t>{0x03, 0x02, 0x23, 0x07}));
    }
  }
};

TEST_P(ShaderUnicodeBinaryTest, CompilesCachesAndInvalidatesNestedUnicodeInclude) {
  const auto first = Compile();
  ASSERT_TRUE(first) << first.message;
  ExpectMagic(first.value);
  ExpectNativeBytes(ArtifactPath(), first.value);
  const auto read = ShaderCompiler::ReadBinaryFile(PathToUtf8(ArtifactPath()));
  ASSERT_TRUE(read) << read.message;
  EXPECT_EQ(read.value, first.value);

  // Deterministic timestamps prove that a repeated call reads the existing
  // artifact instead of silently compiling/writing the same bytes again.
  const auto now = fs::file_time_type::clock::now();
  SetSourceTimes(now - std::chrono::seconds(20));
  fs::last_write_time(ArtifactPath(), now - std::chrono::seconds(10));
  const auto cached_time = fs::last_write_time(ArtifactPath());
  ASSERT_TRUE(ShaderCompiler::IsCachedArtifactCurrent(Path(kFragment), ArtifactPath()));
  const auto cached = Compile();
  ASSERT_TRUE(cached) << cached.message;
  EXPECT_EQ(cached.value, first.value);
  EXPECT_EQ(fs::last_write_time(ArtifactPath()), cached_time);

  ASSERT_TRUE(Write(kNested,
      "float4 NestedColor() { return float4(0, 1, 0, 1); }\n"));
  fs::last_write_time(Path(kNested), now - std::chrono::seconds(5));
  ASSERT_FALSE(ShaderCompiler::IsCachedArtifactCurrent(Path(kFragment), ArtifactPath()));
  const auto changed = Compile();
  ASSERT_TRUE(changed) << changed.message;
  ExpectMagic(changed.value);
  EXPECT_NE(changed.value, first.value);
  ExpectNativeBytes(ArtifactPath(), changed.value);
  EXPECT_TRUE(ShaderCompiler::IsCachedArtifactCurrent(Path(kFragment), ArtifactPath()));
}

TEST_P(ShaderUnicodeBinaryTest, MissingNestedIncludeNeverReturnsTheOldArtifact) {
  const auto first = Compile();
  ASSERT_TRUE(first) << first.message;
  ExpectMagic(first.value);
  std::error_code error;
  ASSERT_TRUE(fs::remove(Path(kNested), error)) << error.message();
  EXPECT_FALSE(ShaderCompiler::IsCachedArtifactCurrent(Path(kFragment), ArtifactPath()));
  const auto missing = Compile();
  EXPECT_FALSE(missing);
  EXPECT_EQ(missing.error, ShaderCompilerError::CompilationFailed);
  EXPECT_TRUE(missing.value.empty());
  EXPECT_NE(missing.message.find(Utf8(u8"表面.frag.slang")), std::string::npos);
  // Failed recompilation must not overwrite the last successfully built file.
  ExpectNativeBytes(ArtifactPath(), first.value);
}

TEST_P(ShaderUnicodeBinaryTest, SameSourceCompilesDifferentEntryPointsInOneSession) {
  constexpr std::u8string_view source = u8"多入口 🌍/片段.frag.slang";
  constexpr std::u8string_view include = u8"多入口 🌍/共用 🧪.slangh";
  ASSERT_TRUE(Write(include,
      "float4 EntryColor() { return float4(0.25, 0.5, 0.75, 1); }\n"));
  ASSERT_TRUE(Write(source, Utf8(u8R"slang(
#include "./共用 🧪.slangh"
[shader("fragment")]
float4 main() : SV_Target0 { return EntryColor(); }
[shader("fragment")]
float4 alternate() : SV_Target0 { return 1.0 - EntryColor(); }
)slang")));
  const auto compile_entry = [&](const std::string& entry) {
    // No disk output: each request must pass through in-process compilation,
    // so an output-path cache cannot hide a duplicate Slang module identity.
    return ShaderCompiler::CompileSlangToBinary(
        PathToUtf8(Path(source)), GetParam(), entry);
  };
  const auto first = compile_entry("main");
  ASSERT_TRUE(first) << first.message;
  ExpectMagic(first.value);
  const auto alternate = compile_entry("alternate");
  ASSERT_TRUE(alternate) << alternate.message;
  ExpectMagic(alternate.value);
  EXPECT_NE(alternate.value, first.value);
  const auto repeated = compile_entry("main");
  ASSERT_TRUE(repeated) << repeated.message;
  EXPECT_EQ(repeated.value, first.value);
}

// Both backends compile in process with the CMake-selected Slang/DXC runtime;
// these tests create no window, RHI device, network request or external process.
INSTANTIATE_TEST_SUITE_P(
    OfflineSlang, ShaderUnicodeBinaryTest,
    ::testing::Values(RHIShaderTarget::SPIRV, RHIShaderTarget::DXIL),
    [](const ::testing::TestParamInfo<RHIShaderTarget>& info) {
      return info.param == RHIShaderTarget::DXIL ? "DXIL" : "SPIRV";
    });

}  // namespace
}  // namespace leisure
