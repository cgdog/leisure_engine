#include <leisure/animation/animation.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/resource_manager.h>
#include <leisure/core/texture_mip_chain.h>
#include <leisure/rhi/rhi_command_buffer.h>
#include <leisure/scene/scene.h>

#include "../src/core/linear_image_rgba.h"

#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <utility>

#include <gtest/gtest.h>

namespace leisure {
namespace {

TEST(LinearEnvironmentImageTest, PreservesLdrRgbTransferAndAlphaCoverage) {
  std::array<uint8_t, 256 * 4> rgba{};
  for (std::size_t value = 0; value < 256; ++value) {
    rgba[4 * value] = static_cast<uint8_t>(value);
    rgba[4 * value + 1] = static_cast<uint8_t>(255 - value);
    rgba[4 * value + 2] = static_cast<uint8_t>(value);
    rgba[4 * value + 3] = static_cast<uint8_t>(value);
  }

  const auto output = detail::LinearizeLdrImageRgba(rgba);
  ASSERT_EQ(output.size(), rgba.size());
  for (std::size_t i = 0; i < rgba.size(); ++i) {
    const auto coverage = static_cast<float>(rgba[i]) / 255.0f;
    const float expected = i % 4 == 3 ? coverage : std::pow(coverage, 2.2f);
    EXPECT_EQ(output[i], expected) << "channel sample " << i;
  }
}

TEST(TextureMipChainTest, BuildsCompleteLinearRgba8Chain) {
  std::vector<uint8_t> pixels(4u * 2u * 4u, 0u);
  for (size_t pixel = 0; pixel < 8u; ++pixel) {
    pixels[pixel * 4u + 0u] = static_cast<uint8_t>(pixel * 16u);
    pixels[pixel * 4u + 3u] = 255u;
  }

  const auto levels = BuildTextureMipChainRGBA8(
      pixels.data(), pixels.size(), 4u, 2u, TextureMipSemantic::Linear);
  ASSERT_EQ(levels.size(), 3u);
  EXPECT_EQ(levels[0].width, 4u);
  EXPECT_EQ(levels[0].height, 2u);
  EXPECT_EQ(levels[1].width, 2u);
  EXPECT_EQ(levels[1].height, 1u);
  EXPECT_EQ(levels[2].width, 1u);
  EXPECT_EQ(levels[2].height, 1u);
  EXPECT_EQ(levels[2].pixels.size(), 4u);
  EXPECT_EQ(levels[2].pixels[3], 255u);
}

TEST(TextureMipChainTest, AveragesSrgbColorInLinearLight) {
  constexpr std::array<uint8_t, 8> pixels = {
      0u, 0u, 0u, 255u, 255u, 255u, 255u, 255u,
  };
  const auto linear = BuildTextureMipChainRGBA8(
      pixels.data(), pixels.size(), 2u, 1u, TextureMipSemantic::Linear);
  const auto srgb = BuildTextureMipChainRGBA8(
      pixels.data(), pixels.size(), 2u, 1u, TextureMipSemantic::Srgb);
  ASSERT_EQ(linear.size(), 2u);
  ASSERT_EQ(srgb.size(), 2u);
  EXPECT_EQ(linear[1].pixels[0], 128u);
  EXPECT_NEAR(static_cast<int>(srgb[1].pixels[0]), 188, 1);
  EXPECT_GT(srgb[1].pixels[0], linear[1].pixels[0]);
}

TEST(TextureMipChainTest, RejectsInsufficientSourceData) {
  constexpr std::array<uint8_t, 4> pixel = {0u, 0u, 0u, 255u};
  EXPECT_TRUE(BuildTextureMipChainRGBA8(pixel.data(), pixel.size(), 2u, 2u,
                                       TextureMipSemantic::Linear)
                  .empty());
}

TEST(TextureMipChainTest, RenormalizesNormalMapMips) {
  constexpr std::array<uint8_t, 16> pixels = {
      255u, 128u, 128u,  64u, 128u, 255u, 128u, 128u,
      128u, 128u, 255u, 192u, 128u, 128u, 255u, 255u,
  };
  const auto normal = BuildTextureMipChainRGBA8(
      pixels.data(), pixels.size(), 2u, 2u, TextureMipSemantic::NormalMap);
  const auto linear = BuildTextureMipChainRGBA8(
      pixels.data(), pixels.size(), 2u, 2u, TextureMipSemantic::Linear);
  ASSERT_EQ(normal.size(), 2u);
  ASSERT_EQ(linear.size(), 2u);

  auto decoded_length = [](const std::vector<uint8_t> &rgba) {
    const float x = static_cast<float>(rgba[0]) / 127.5f - 1.0f;
    const float y = static_cast<float>(rgba[1]) / 127.5f - 1.0f;
    const float z = static_cast<float>(rgba[2]) / 127.5f - 1.0f;
    return std::sqrt(x * x + y * y + z * z);
  };
  EXPECT_NEAR(decoded_length(normal[1].pixels), 1.0f, 0.015f);
  EXPECT_LT(decoded_length(linear[1].pixels), 0.75f);
  EXPECT_EQ(normal[1].pixels[3], linear[1].pixels[3]);
}

class FakeRHIDevice final : public IRHIDevice {
public:
  explicit FakeRHIDevice(RHIBackend backend = RHIBackend::Vulkan)
      : backend_(backend) {}

  bool Initialize() override { return true; }
  RHIBackend GetBackend() const noexcept override { return backend_; }
  void WaitIdle() override {}
  std::string GetDeviceName() const override { return "Fake RHI Device"; }
  IRHICommandQueue* GetQueue(RHIQueueType) const override { return nullptr; }
  std::unique_ptr<IRHITimelineFence>
  CreateTimelineFence(uint64_t) override { return nullptr; }
  bool SupportsTextureFormat(RHIFormat format) const override {
    return HasTextureFormatFeatures(
        GetTextureFormatFeatures(format),
        TextureFormatFeature(RHITextureFormatFeature::Sampled));
  }
  RHITextureFormatFeatureFlags
  GetTextureFormatFeatures(RHIFormat format) const override {
    auto iter = format_features_.find(format);
    return iter != format_features_.end() ? iter->second : 0u;
  }
  RHIBackendCapabilities GetCapabilities() const override { return {}; }
  std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer(
      const RHICommandBufferDesc&) override {
    return nullptr;
  }

  void SetUploadable(RHIFormat format) {
    format_features_[format] =
        TextureFormatFeature(RHITextureFormatFeature::Sampled) |
        TextureFormatFeature(RHITextureFormatFeature::TransferDst);
  }

  void SetSampledOnly(RHIFormat format) {
    format_features_[format] =
        TextureFormatFeature(RHITextureFormatFeature::Sampled);
  }

private:
  RHIBackend backend_ = RHIBackend::Vulkan;
  std::unordered_map<RHIFormat, RHITextureFormatFeatureFlags>
      format_features_;
};

void WriteTinyBmp(const std::filesystem::path &path) {
  constexpr std::array<unsigned char, 58> kBmp = {
      0x42, 0x4d, 0x3a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00,
      0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
      0x00, 0x00, 0x01, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00,
      0x00, 0x00, 0x13, 0x0b, 0x00, 0x00, 0x13, 0x0b, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0xff, 0xff, 0xff,
  };
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char *>(kBmp.data()),
             static_cast<std::streamsize>(kBmp.size()));
}

void WriteTinyHdr(const std::filesystem::path &path) {
  const char header[] = "#?RADIANCE\n"
                        "FORMAT=32-bit_rle_rgbe\n"
                        "\n"
                        "-Y 1 +X 1\n";
  constexpr unsigned char kPixel[] = {128, 128, 128, 129};
  std::ofstream file(path, std::ios::binary);
  file.write(header, static_cast<std::streamsize>(sizeof(header) - 1));
  file.write(reinterpret_cast<const char *>(kPixel),
             static_cast<std::streamsize>(sizeof(kPixel)));
}

void WriteMinimalTriangleGLTFWithInvalidTextureSource(
    const std::filesystem::path &path) {
  const std::filesystem::path buffer_path = path.parent_path() / "mesh.bin";
  {
    std::ofstream buffer(buffer_path, std::ios::binary);
    const float positions[] = {
        0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
    };
    const uint16_t indices[] = {0, 1, 2};
    buffer.write(reinterpret_cast<const char *>(positions),
                 static_cast<std::streamsize>(sizeof(positions)));
    buffer.write(reinterpret_cast<const char *>(indices),
                 static_cast<std::streamsize>(sizeof(indices)));
  }

  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file <<
      R"({
  "asset": {"version": "2.0"},
  "buffers": [
    {"uri": "mesh.bin", "byteLength": 42}
  ],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 36, "target": 34962},
    {"buffer": 0, "byteOffset": 36, "byteLength": 6, "target": 34963}
  ],
  "accessors": [
    {
      "bufferView": 0,
      "componentType": 5126,
      "count": 3,
      "type": "VEC3",
      "min": [0.0, 0.0, 0.0],
      "max": [1.0, 1.0, 0.0]
    },
    {
      "bufferView": 1,
      "componentType": 5123,
      "count": 3,
      "type": "SCALAR"
    }
  ],
  "images": [],
  "textures": [
    {"source": 12}
  ],
  "materials": [
    {
      "pbrMetallicRoughness": {
        "baseColorTexture": {"index": 0}
      }
    }
  ],
  "meshes": [
    {
      "primitives": [
        {
          "attributes": {"POSITION": 0},
          "indices": 1,
          "material": 0
        }
      ]
    }
  ],
  "nodes": [
    {"mesh": 0}
  ],
  "scenes": [
    {"nodes": [0]}
  ],
  "scene": 0
})";
}

void WriteMinimalTriangleGLTFWithExternalTextures(
    const std::filesystem::path &path) {
  const std::filesystem::path buffer_path = path.parent_path() / "mesh.bin";
  {
    std::ofstream buffer(buffer_path, std::ios::binary);
    const float positions[] = {
        0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
    };
    const uint16_t indices[] = {0, 1, 2};
    buffer.write(reinterpret_cast<const char *>(positions),
                 static_cast<std::streamsize>(sizeof(positions)));
    buffer.write(reinterpret_cast<const char *>(indices),
                 static_cast<std::streamsize>(sizeof(indices)));
  }
  WriteTinyBmp(path.parent_path() / "albedo.bmp");
  const std::array<uint8_t, 26> roughness = {
      0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1, 0, 32, 32,
      255, 0, 0, 255, 0, 255, 0, 255,
  };
  std::ofstream texture(path.parent_path() / "roughness.tga", std::ios::binary);
  texture.write(reinterpret_cast<const char *>(roughness.data()),
                static_cast<std::streamsize>(roughness.size()));

  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file <<
      R"({
  "asset": {"version": "2.0"},
  "buffers": [{"uri": "mesh.bin", "byteLength": 42}],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 36, "target": 34962},
    {"buffer": 0, "byteOffset": 36, "byteLength": 6, "target": 34963}
  ],
  "accessors": [
    {
      "bufferView": 0,
      "componentType": 5126,
      "count": 3,
      "type": "VEC3",
      "min": [0.0, 0.0, 0.0],
      "max": [1.0, 1.0, 0.0]
    },
    {
      "bufferView": 1,
      "componentType": 5123,
      "count": 3,
      "type": "SCALAR"
    }
  ],
  "images": [{"uri": "albedo.bmp"}, {"uri": "roughness.tga"}],
  "textures": [{"source": 0}, {"source": 1}],
  "materials": [
    {
      "pbrMetallicRoughness": {
        "baseColorTexture": {"index": 0},
        "metallicRoughnessTexture": {"index": 1}
      }
    }
  ],
  "meshes": [
    {
      "primitives": [
        {
          "attributes": {"POSITION": 0},
          "indices": 1,
          "material": 0
        }
      ]
    }
  ],
  "nodes": [{"mesh": 0}],
  "scenes": [{"nodes": [0]}],
  "scene": 0
})";
}

void WriteMinimalTriangleGLTFWithAlphaMaterials(
    const std::filesystem::path &path) {
  const std::filesystem::path buffer_path = path.parent_path() / "mesh.bin";
  {
    std::ofstream buffer(buffer_path, std::ios::binary);
    const float positions[] = {
        0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
    };
    const uint16_t indices[] = {0, 1, 2};
    buffer.write(reinterpret_cast<const char *>(positions),
                 static_cast<std::streamsize>(sizeof(positions)));
    buffer.write(reinterpret_cast<const char *>(indices),
                 static_cast<std::streamsize>(sizeof(indices)));
  }

  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file << R"({
  "asset": {"version": "2.0"},
  "buffers": [{"uri": "mesh.bin", "byteLength": 42}],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 36, "target": 34962},
    {"buffer": 0, "byteOffset": 36, "byteLength": 6, "target": 34963}
  ],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
     "min": [0, 0, 0], "max": [1, 1, 0]},
    {"bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR"}
  ],
  "materials": [
    {"name": "opaque"},
    {"name": "masked", "alphaMode": "MASK", "alphaCutoff": 0.37,
     "doubleSided": true},
    {"name": "blended", "alphaMode": "BLEND", "doubleSided": true}
  ],
  "meshes": [{"primitives": [{
    "attributes": {"POSITION": 0}, "indices": 1, "material": 0
  }]}],
  "nodes": [{"mesh": 0}],
  "scenes": [{"nodes": [0]}],
  "scene": 0
})";
}

void WriteMinimalTriangleGLTFWithNormalizedTexcoords(
    const std::filesystem::path &path,
    std::string_view nodes = R"([{"mesh": 0}])") {
  const std::filesystem::path buffer_path =
      path.parent_path() / "normalized_texcoords.bin";
  {
    std::ofstream buffer(buffer_path, std::ios::binary);
    const float positions[] = {
        0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
    };
    const uint8_t texcoords[] = {0, 0, 255, 0, 0, 255};
    const uint16_t indices[] = {0, 1, 2};
    buffer.write(reinterpret_cast<const char *>(positions),
                 static_cast<std::streamsize>(sizeof(positions)));
    buffer.write(reinterpret_cast<const char *>(texcoords),
                 static_cast<std::streamsize>(sizeof(texcoords)));
    buffer.write(reinterpret_cast<const char *>(indices),
                 static_cast<std::streamsize>(sizeof(indices)));
  }

  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file << R"({
  "asset": {"version": "2.0"},
  "buffers": [{"uri": "normalized_texcoords.bin", "byteLength": 48}],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 36, "target": 34962},
    {"buffer": 0, "byteOffset": 36, "byteLength": 6, "target": 34962},
    {"buffer": 0, "byteOffset": 42, "byteLength": 6, "target": 34963}
  ],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
     "min": [0, 0, 0], "max": [1, 1, 0]},
    {"bufferView": 1, "componentType": 5121, "normalized": true,
     "count": 3, "type": "VEC2"},
    {"bufferView": 2, "componentType": 5123, "count": 3, "type": "SCALAR"}
  ],
  "meshes": [{"primitives": [{
    "attributes": {"POSITION": 0, "TEXCOORD_0": 1}, "indices": 2
  }]}],
  "nodes": )" << nodes << R"(,
  "scenes": [{"nodes": [0]}],
  "scene": 0
})";
}

std::string DiagnosticPath(const std::filesystem::path& path) {
  const auto utf8 = path.u8string();
  return std::string(utf8.begin(), utf8.end());
}

void ExpectMissingPathDiagnostics(const std::string &error,
                                  const std::filesystem::path &root,
                                  const std::string &requested_path) {
  const std::string relative_path =
      requested_path.substr(requested_path.find("://") + 3);
  const auto normalized_root_path = std::filesystem::canonical(root);
  const std::string normalized_root = DiagnosticPath(normalized_root_path);
  const std::string expected_resolved =
      DiagnosticPath((normalized_root_path / relative_path).lexically_normal());
  EXPECT_NE(error.find("resource '" + requested_path + "'"), std::string::npos);
  EXPECT_NE(error.find("resolved '" + expected_resolved + "'"),
            std::string::npos);
  EXPECT_NE(error.find("mount '" + normalized_root + "'"), std::string::npos);
  EXPECT_NE(error.find("(missing)"), std::string::npos);
}

void ExpectExistingPathDiagnostics(const std::string &error,
                                   const std::filesystem::path &root,
                                   const std::string &requested_path) {
  const std::string relative_path =
      requested_path.substr(requested_path.find("://") + 3);
  const std::string normalized_root =
      DiagnosticPath(std::filesystem::weakly_canonical(root));
  const std::string expected_resolved =
      DiagnosticPath(std::filesystem::weakly_canonical(root / relative_path));
  EXPECT_NE(error.find("resource '" + requested_path + "'"), std::string::npos);
  EXPECT_NE(error.find("resolved '" + expected_resolved + "'"),
            std::string::npos);
  EXPECT_NE(error.find("mount '" + normalized_root + "'"), std::string::npos);
  EXPECT_NE(error.find("(exists)"), std::string::npos);
}

TEST(ResourceManagerTest, TextureCacheKeySeparatesSrgbAndLinearLoads) {
  const std::string resolved_path = "/assets/textures/albedo.png";

  const std::string srgb_key =
      ResourceManager::BuildTextureCacheKey(resolved_path, true);
  const std::string linear_key =
      ResourceManager::BuildTextureCacheKey(resolved_path, false);

  EXPECT_NE(srgb_key, linear_key);
  EXPECT_EQ(srgb_key, "/assets/textures/albedo.png#srgb");
  EXPECT_EQ(linear_key, "/assets/textures/albedo.png#linear");
}

TEST(ResourceManagerTest, TextureCacheKeyPreservesResolvedPathVerbatim) {
  const std::string resolved_path = "/assets/textures/albedo.png#custom";

  EXPECT_EQ(ResourceManager::BuildTextureCacheKey(resolved_path, true),
            "/assets/textures/albedo.png#custom#srgb");
  EXPECT_EQ(ResourceManager::BuildTextureCacheKey(resolved_path, false),
            "/assets/textures/albedo.png#custom#linear");
}

TEST(ResourceManagerTest, TextureCacheKeyKeepsDifferentPathsDistinct) {
  const std::string first =
      ResourceManager::BuildTextureCacheKey("/a/shared.png", true);
  const std::string second =
      ResourceManager::BuildTextureCacheKey("/b/shared.png", true);

  EXPECT_NE(first, second);
}

TEST(ResourceManagerTest, TextureUploadFormatPrefersRequestedSrgb) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::R8G8B8A8_SRGB);
  device.SetUploadable(RHIFormat::R8G8B8A8_UNORM);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseTextureUploadFormat(&device, true);

  EXPECT_TRUE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R8G8B8A8_SRGB);
  EXPECT_EQ(choice.selected_format, RHIFormat::R8G8B8A8_SRGB);
}

TEST(ResourceManagerTest, TextureUploadFormatFallsBackFromSrgbToUnorm) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::R8G8B8A8_UNORM);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseTextureUploadFormat(&device, true);

  EXPECT_TRUE(choice.supported);
  EXPECT_TRUE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R8G8B8A8_SRGB);
  EXPECT_EQ(choice.selected_format, RHIFormat::R8G8B8A8_UNORM);
}

TEST(ResourceManagerTest, TextureUploadFormatKeepsLinearUnorm) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::R8G8B8A8_UNORM);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseTextureUploadFormat(&device, false);

  EXPECT_TRUE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R8G8B8A8_UNORM);
  EXPECT_EQ(choice.selected_format, RHIFormat::R8G8B8A8_UNORM);
}

TEST(ResourceManagerTest, TextureUploadFormatReportsUnsupported) {
  FakeRHIDevice device;

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseTextureUploadFormat(&device, true);

  EXPECT_FALSE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R8G8B8A8_SRGB);
  EXPECT_EQ(choice.selected_format, RHIFormat::R8G8B8A8_SRGB);
}

TEST(ResourceManagerTest, TextureUploadFormatRequiresTransferDst) {
  FakeRHIDevice device;
  device.SetSampledOnly(RHIFormat::R8G8B8A8_SRGB);
  device.SetSampledOnly(RHIFormat::R8G8B8A8_UNORM);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseTextureUploadFormat(&device, true);

  EXPECT_FALSE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R8G8B8A8_SRGB);
  EXPECT_EQ(choice.selected_format, RHIFormat::R8G8B8A8_SRGB);
}

TEST(ResourceManagerTest, TextureLoadUnsupportedFormatReportsFeatureNames) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      u8"leisure_resource_manager_texture_diagnostics_水草 🐟";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "textures");
  WriteTinyBmp(root / "textures" / "albedo.bmp");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const TextureResourceHandle texture =
      resources.LoadTexture("game://textures/albedo.bmp", true);

  ASSERT_FALSE(texture.IsValid());
  ASSERT_EQ(resources.GetTexture(texture), nullptr);
  const std::string &error = resources.GetLastError();
  EXPECT_NE(error.find("R8G8B8A8_SRGB"), std::string::npos);
  EXPECT_NE(error.find("Sampled|TransferDst"), std::string::npos);
  EXPECT_NE(error.find("selected features None"), std::string::npos);
  ExpectExistingPathDiagnostics(error, root, "game://textures/albedo.bmp");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     TextureLoadGpuCreateFailureReportsPathResolutionContext) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_texture_gpu_failure_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "textures");
  WriteTinyBmp(root / "textures" / "albedo.bmp");

  FakeRHIDevice device(RHIBackend::D3D12);
  device.SetUploadable(RHIFormat::R8G8B8A8_SRGB);
  device.SetUploadable(RHIFormat::R8G8B8A8_UNORM);

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(&device, locator);

  const TextureResourceHandle texture =
      resources.LoadTexture("game://textures/albedo.bmp", true);

  ASSERT_FALSE(texture.IsValid());
  ASSERT_EQ(resources.GetTexture(texture), nullptr);
  const std::string &error = resources.GetLastError();
  EXPECT_NE(error.find("Failed to create GPU texture for image"),
            std::string::npos);
  ExpectExistingPathDiagnostics(error, root, "game://textures/albedo.bmp");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, TextureLoadMissingFileReportsPathResolutionContext) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_missing_texture_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "textures");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const TextureResourceHandle texture =
      resources.LoadTexture("game://textures/missing.png", true);

  ASSERT_FALSE(texture.IsValid());
  ASSERT_EQ(resources.GetTexture(texture), nullptr);
  ExpectMissingPathDiagnostics(resources.GetLastError(), root,
                               "game://textures/missing.png");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, MeshLoadMissingFileReportsPathResolutionContext) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_missing_mesh_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "meshes");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const MeshResourceHandle mesh =
      resources.LoadMesh("game://meshes/missing.obj");

  ASSERT_FALSE(mesh.IsValid());
  ASSERT_EQ(resources.GetMesh(mesh), nullptr);
  ExpectMissingPathDiagnostics(resources.GetLastError(), root,
                               "game://meshes/missing.obj");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, MeshResourceHandlesCacheAndInvalidateOnClear) {
  ResourceLocator locator;
  ResourceManager resources(nullptr, locator);

  const MeshResourceHandle cube =
      resources.CreateProceduralMesh(PrimitiveMeshType::Cube);
  ASSERT_TRUE(cube.IsValid());
  const Mesh *cube_mesh = resources.GetMesh(cube);
  ASSERT_NE(cube_mesh, nullptr);
  EXPECT_EQ(cube_mesh->GetVertexCount(), 24u);
  EXPECT_EQ(cube_mesh->GetIndexCount(), 36u);

  const MeshResourceHandle cached_cube =
      resources.CreateProceduralMesh(PrimitiveMeshType::Cube);
  EXPECT_EQ(cube, cached_cube);
  EXPECT_EQ(resources.GetMesh(cached_cube), cube_mesh);

  resources.ClearCache();
  EXPECT_EQ(resources.GetMesh(cube), nullptr);

  const MeshResourceHandle reloaded_cube =
      resources.CreateProceduralMesh(PrimitiveMeshType::Cube);
  ASSERT_TRUE(reloaded_cube.IsValid());
  EXPECT_NE(reloaded_cube, cube);
  EXPECT_NE(resources.GetMesh(reloaded_cube), nullptr);
}

TEST(ResourceManagerTest, CylinderPrimitiveHasSideStripAndTwoCaps) {
  ResourceLocator locator;
  ResourceManager resources(nullptr, locator);

  const MeshResourceHandle cylinder =
      resources.CreateProceduralMesh(PrimitiveMeshType::Cylinder);
  ASSERT_TRUE(cylinder.IsValid());
  const Mesh *mesh = resources.GetMesh(cylinder);
  ASSERT_NE(mesh, nullptr);
  const MeshData data = mesh->ToMeshData();
  ASSERT_EQ(data.vertices.size(), 134u);
  ASSERT_EQ(data.indices.size(), 384u);

  // Side strip: 32 segments, two vertices per segment boundary, six indices
  // per quad; then the top (34 vertices) and bottom (34 vertices) caps.
  EXPECT_EQ(data.indices[0], 0u);
  EXPECT_EQ(data.indices[1], 1u);
  EXPECT_EQ(data.indices[2], 2u);
  EXPECT_EQ(data.indices[191], 64u);
  EXPECT_EQ(data.vertices[66].position.x, 0.0f);
  EXPECT_EQ(data.vertices[66].position.y, 0.5f);
  EXPECT_EQ(data.vertices[66].normal.y, 1.0f);
  EXPECT_EQ(data.vertices[100].position.y, -0.5f);
  EXPECT_EQ(data.vertices[100].normal.y, -1.0f);
  // Top cap triangle winding: centre, next ring vertex, current ring vertex.
  EXPECT_EQ(data.indices[192], 66u);
  EXPECT_EQ(data.indices[193], 68u);
  EXPECT_EQ(data.indices[194], 67u);
  // Bottom cap triangle winding is the opposite side: centre, current, next.
  EXPECT_EQ(data.indices[288], 100u);
  EXPECT_EQ(data.indices[289], 101u);
  EXPECT_EQ(data.indices[290], 102u);
}

TEST(ResourceManagerTest, ConePrimitiveHasApexSideRingAndBaseCap) {
  ResourceLocator locator;
  ResourceManager resources(nullptr, locator);

  const MeshResourceHandle cone =
      resources.CreateProceduralMesh(PrimitiveMeshType::Cone);
  ASSERT_TRUE(cone.IsValid());
  const Mesh *mesh = resources.GetMesh(cone);
  ASSERT_NE(mesh, nullptr);
  const MeshData data = mesh->ToMeshData();
  ASSERT_EQ(data.vertices.size(), 35u);
  ASSERT_EQ(data.indices.size(), 192u);

  // Apex, 33 side-ring vertices, then one base-centre vertex.
  EXPECT_EQ(data.vertices[0].position.y, 0.5f);
  EXPECT_EQ(data.vertices[0].normal.y, 1.0f);
  EXPECT_EQ(data.vertices[34].position.y, -0.5f);
  EXPECT_EQ(data.vertices[34].normal.y, -1.0f);
  // Side triangles fan from the apex; the base cap faces down.
  EXPECT_EQ(data.indices[0], 0u);
  EXPECT_EQ(data.indices[1], 2u);
  EXPECT_EQ(data.indices[2], 1u);
  EXPECT_EQ(data.indices[93], 0u);
  EXPECT_EQ(data.indices[94], 33u);
  EXPECT_EQ(data.indices[95], 32u);
  EXPECT_EQ(data.indices[96], 34u);
  EXPECT_EQ(data.indices[97], 1u);
  EXPECT_EQ(data.indices[98], 2u);
  EXPECT_EQ(data.indices[189], 34u);
  EXPECT_EQ(data.indices[190], 32u);
  EXPECT_EQ(data.indices[191], 33u);
}

TEST(ResourceManagerTest, PrimitiveMeshNamesRoundTripAndRejectUnknownNames) {
  for (PrimitiveMeshType type :
       {PrimitiveMeshType::Cube, PrimitiveMeshType::Sphere,
        PrimitiveMeshType::Icosphere, PrimitiveMeshType::Capsule,
        PrimitiveMeshType::Quad, PrimitiveMeshType::Cylinder,
        PrimitiveMeshType::Cone}) {
    ASSERT_EQ(ParsePrimitiveMeshType(ToString(type)), type);
  }
  EXPECT_FALSE(ParsePrimitiveMeshType("triangle").has_value());
}

TEST(ResourceManagerTest, CustomTriangleMeshValidationRejectsMalformedData) {
  MeshData mesh;
  EXPECT_FALSE(RenderAssetManager::ValidateCustomMeshData(mesh).empty());

  mesh.vertices.resize(3);
  mesh.indices = {0, 1};
  EXPECT_NE(RenderAssetManager::ValidateCustomMeshData(mesh).find("divisible"),
            std::string::npos);

  mesh.indices = {0, 1, 3};
  EXPECT_NE(
      RenderAssetManager::ValidateCustomMeshData(mesh).find("out of range"),
      std::string::npos);

  mesh.indices = {0, 1, 2};
  EXPECT_TRUE(RenderAssetManager::ValidateCustomMeshData(mesh).empty());
}

TEST(ResourceManagerTest, ModelLoadMissingFileReportsPathResolutionContext) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_missing_gltf_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "models");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle model =
      resources.LoadModel("game://models/missing.glb");

  ASSERT_FALSE(model.IsValid());
  ASSERT_EQ(resources.GetModel(model), nullptr);
  ExpectMissingPathDiagnostics(resources.GetLastError(), root,
                               "game://models/missing.glb");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, ModelLoadInvalidFileReportsPathResolutionContext) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_invalid_gltf_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "models");
  std::ofstream(root / "models" / "broken.gltf") << "{ not valid gltf json";

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle model =
      resources.LoadModel("game://models/broken.gltf");

  ASSERT_FALSE(model.IsValid());
  ASSERT_EQ(resources.GetModel(model), nullptr);
  const std::string &error = resources.GetLastError();
  EXPECT_NE(error.find("glTF parse failed"), std::string::npos);
  ExpectExistingPathDiagnostics(error, root, "game://models/broken.gltf");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     ModelLoadInvalidTextureSourceReportsSubresourceDiagnostic) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_gltf_subresource_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "models");
  WriteMinimalTriangleGLTFWithInvalidTextureSource(
      root / "models" / "invalid_texture_source.gltf");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle model_handle =
      resources.LoadModel("game://models/invalid_texture_source.gltf");
  const ModelResource *model = resources.GetModel(model_handle);

  ASSERT_NE(model, nullptr);
  EXPECT_TRUE(model->IsLoaded());
  EXPECT_TRUE(resources.GetLastError().empty());
  EXPECT_TRUE(model->GetTextures().empty());
  EXPECT_EQ(resources.GetTextureCount(), 0u);
  ASSERT_TRUE(model->HasSubresourceDiagnostics());
  ASSERT_EQ(model->GetSubresourceDiagnostics().size(), 1u);
  const ModelSubresourceDiagnostic &diagnostic =
      model->GetSubresourceDiagnostics()[0];
  EXPECT_EQ(diagnostic.kind, "texture");
  EXPECT_EQ(diagnostic.source_index, 0);
  EXPECT_TRUE(diagnostic.uri.empty());
  EXPECT_TRUE(diagnostic.resolved_path.empty());
  EXPECT_NE(diagnostic.detail.find("invalid image source 12"),
            std::string::npos);

  const ModelResourceHandle cached_handle =
      resources.LoadModel("game://models/invalid_texture_source.gltf");
  EXPECT_EQ(cached_handle, model_handle);
  EXPECT_EQ(resources.GetModel(cached_handle), model);

  resources.ClearCache();
  EXPECT_EQ(resources.GetModel(model_handle), nullptr);

  const ModelResourceHandle reloaded_handle =
      resources.LoadModel("game://models/invalid_texture_source.gltf");
  ASSERT_TRUE(reloaded_handle.IsValid());
  EXPECT_NE(reloaded_handle, model_handle);
  const ModelResource *reloaded_model = resources.GetModel(reloaded_handle);
  ASSERT_NE(reloaded_model, nullptr);
  EXPECT_TRUE(reloaded_model->GetTextures().empty());
  EXPECT_EQ(resources.GetTextureCount(), 0u);

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     PreparedModelKeepsWorkerDataIsolatedUntilCommit) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      u8"leisure_resource_manager_prepared_model_鱼缸 🐟";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "models");
  WriteMinimalTriangleGLTFWithExternalTextures(
      root / "models" / u8"群游 🐠.gltf");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  PreparedModel prepared =
      resources.PrepareModel("game://models/群游 🐠.gltf");
  ASSERT_TRUE(prepared.IsValid()) << prepared.GetError();
  EXPECT_EQ(prepared.GetTextureCount(), 2u);
  EXPECT_EQ(resources.GetModelCount(), 0u);
  EXPECT_EQ(resources.GetTextureCount(), 0u);

  const PreparedModelCommitResult pending =
      resources.CommitPreparedModelStep(&prepared, 0, 3);
  EXPECT_EQ(pending.status, PreparedModelCommitStatus::InProgress);
  EXPECT_EQ(pending.committed_textures, 0u);
  EXPECT_EQ(pending.total_textures, 2u);
  EXPECT_EQ(pending.started_uploads, 0u);

  const auto paused = resources.CommitPreparedModelStep(&prepared, 2, 0);
  EXPECT_EQ(paused.status, PreparedModelCommitStatus::InProgress);
  EXPECT_EQ(paused.committed_textures, 0u);
  EXPECT_EQ(paused.started_uploads, 0u);

  ResourceManager other_resources(nullptr, locator);
  const PreparedModelCommitResult wrong_manager =
      other_resources.CommitPreparedModelStep(&prepared, 1);
  EXPECT_EQ(wrong_manager.status, PreparedModelCommitStatus::Failed);
  EXPECT_NE(other_resources.GetLastError().find("original ResourceManager"),
            std::string::npos);

  const auto partial = resources.CommitPreparedModelStep(&prepared, 1, 2);
  EXPECT_EQ(partial.status, PreparedModelCommitStatus::InProgress);
  EXPECT_EQ(partial.committed_textures, 1u);
  EXPECT_EQ(partial.started_uploads, 1u);
  EXPECT_FALSE(partial.model.IsValid());
  EXPECT_EQ(resources.GetModelCount(), 0u);

  const auto completed = resources.CommitPreparedModelStep(&prepared);
  EXPECT_EQ(completed.status, PreparedModelCommitStatus::Complete);
  EXPECT_EQ(completed.committed_textures, 2u);
  EXPECT_EQ(completed.started_uploads, 1u);
  const ModelResourceHandle handle = completed.model;
  ASSERT_TRUE(handle.IsValid()) << resources.GetLastError();
  const ModelResource *model = resources.GetModel(handle);
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->GetPath(), DiagnosticPath(std::filesystem::canonical(
      root / "models" / u8"群游 🐠.gltf")));
  ASSERT_EQ(model->GetTextures().size(), 2u);
  const Texture *texture = resources.GetTexture(model->GetTextures()[0]);
  ASSERT_NE(texture, nullptr);
  EXPECT_TRUE(texture->IsLoaded());
  EXPECT_EQ(texture->GetInfo().width, 1u);
  EXPECT_EQ(texture->GetInfo().height, 1u);
  const Texture *roughness = resources.GetTexture(model->GetTextures()[1]);
  ASSERT_NE(roughness, nullptr);
  EXPECT_EQ(roughness->GetInfo().width, 2u);
  EXPECT_EQ(roughness->GetInfo().height, 1u);
  EXPECT_EQ(resources.GetModelCount(), 1u);
  EXPECT_EQ(resources.GetTextureCount(), 2u);

  const ModelResourceHandle cached =
      resources.LoadModel("game://models/群游 🐠.gltf");
  EXPECT_EQ(cached, handle);

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, PreparedModelReportsMissingPathWithoutCacheMutation) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_prepared_model_missing_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "models");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);
  PreparedModel prepared =
      resources.PrepareModel("game://models/missing.glb");

  EXPECT_FALSE(prepared.IsValid());
  ExpectMissingPathDiagnostics(prepared.GetError(), root,
                               "game://models/missing.glb");
  EXPECT_EQ(resources.GetModelCount(), 0u);
  EXPECT_EQ(resources.GetTextureCount(), 0u);
  EXPECT_FALSE(
      resources.CommitPreparedModel(std::move(prepared)).IsValid());

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, ModelLoadPreservesGltfAlphaAndTwoSidedState) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_gltf_alpha_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "models");
  WriteMinimalTriangleGLTFWithAlphaMaterials(root / "models" / "alpha.gltf");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);
  const ModelResourceHandle handle =
      resources.LoadModel("game://models/alpha.gltf");
  const ModelResource *model = resources.GetModel(handle);
  ASSERT_NE(model, nullptr) << resources.GetLastError();
  ASSERT_EQ(model->GetMaterials().size(), 3u);

  const Material &opaque = model->GetMaterials()[0];
  EXPECT_EQ(opaque.GetAlphaMode(), MaterialAlphaMode::Opaque);
  EXPECT_FALSE(opaque.IsDoubleSided());
  EXPECT_EQ(opaque.GetRenderState().cull_mode, CullMode::Back);

  const Material &masked = model->GetMaterials()[1];
  EXPECT_EQ(masked.GetAlphaMode(), MaterialAlphaMode::Mask);
  EXPECT_NEAR(masked.GetAlphaCutoff(), 0.37f, 0.0001f);
  EXPECT_TRUE(masked.IsDoubleSided());
  EXPECT_EQ(masked.GetRenderState().cull_mode, CullMode::None);
  EXPECT_FALSE(masked.GetRenderState().blend_enable);
  EXPECT_TRUE(masked.GetRenderState().depth_write_enable);

  const Material &blended = model->GetMaterials()[2];
  EXPECT_EQ(blended.GetAlphaMode(), MaterialAlphaMode::Blend);
  EXPECT_TRUE(blended.IsDoubleSided());
  EXPECT_EQ(blended.GetRenderState().render_queue, RenderQueue::Transparent);
  EXPECT_TRUE(blended.GetRenderState().blend_enable);
  EXPECT_FALSE(blended.GetRenderState().depth_write_enable);

  const MaterialValue *alpha_state = masked.GetParameters().GetValue(
      leisure::ParameterId::Literal("alphaPacked"));
  ASSERT_NE(alpha_state, nullptr);
  ASSERT_EQ(alpha_state->data.size(), sizeof(int32_t));
  int32_t packed_alpha = 0;
  std::memcpy(&packed_alpha, alpha_state->data.data(), sizeof(int32_t));
  EXPECT_EQ(UnpackMaterialAlphaMode(packed_alpha), MaterialAlphaMode::Mask);
  EXPECT_NEAR(UnpackMaterialAlphaCutoff(packed_alpha), 0.37f, 1.0f / 65535.0f);

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, ModelLoadDecodesNormalizedIntegerTexcoords) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_normalized_texcoord_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "models");
  WriteMinimalTriangleGLTFWithNormalizedTexcoords(root / "models" /
                                                   "triangle.gltf");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);
  const ModelResourceHandle handle =
      resources.LoadModel("game://models/triangle.gltf");
  const ModelResource *model = resources.GetModel(handle);
  ASSERT_NE(model, nullptr) << resources.GetLastError();
  ASSERT_EQ(model->GetMeshes().size(), 1u);

  const MeshData mesh = model->GetMeshes()[0].ToMeshDataWithSubmeshes();
  ASSERT_EQ(mesh.vertices.size(), 3u);
  EXPECT_FLOAT_EQ(mesh.vertices[0].texcoord.x, 0.0f);
  EXPECT_FLOAT_EQ(mesh.vertices[0].texcoord.y, 0.0f);
  EXPECT_FLOAT_EQ(mesh.vertices[1].texcoord.x, 1.0f);
  EXPECT_FLOAT_EQ(mesh.vertices[1].texcoord.y, 0.0f);
  EXPECT_FLOAT_EQ(mesh.vertices[2].texcoord.x, 0.0f);
  EXPECT_FLOAT_EQ(mesh.vertices[2].texcoord.y, 1.0f);

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, TextureCacheKeySeparatesNormalMapLoads) {
  const std::string resolved_path = "/assets/textures/shared.png";
  const std::string normal_key = ResourceManager::BuildTextureCacheKey(
      resolved_path, TextureMipSemantic::NormalMap);

  EXPECT_EQ(normal_key, "/assets/textures/shared.png#normal");
  EXPECT_NE(normal_key, ResourceManager::BuildTextureCacheKey(
                            resolved_path, TextureMipSemantic::Linear));
  EXPECT_NE(normal_key, ResourceManager::BuildTextureCacheKey(
                            resolved_path, TextureMipSemantic::Srgb));
}

TEST(ResourceManagerTest, ModelLoadRejectsUnsupportedFormat) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_unsupported_model_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "models");
  std::ofstream(root / "models" / "triangle.obj") << "v 0 0 0\n";

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle model =
      resources.LoadModel("game://models/triangle.obj");

  EXPECT_FALSE(model.IsValid());
  EXPECT_NE(resources.GetLastError().find("Unsupported model format '.obj'"),
            std::string::npos);
  EXPECT_EQ(resources.GetModelCount(), 0u);
  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, ModelLoadImportsFBXHierarchyAndGeometry) {
  const std::filesystem::path asset_root = std::filesystem::path(__FILE__)
                                               .parent_path()
                                               .parent_path()
                                               .parent_path() /
                                           "examples" / "model_loading";

  ResourceLocator locator;
  ASSERT_TRUE(
      locator.Mount({"game", asset_root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle handle = resources.LoadModel("game://cube.fbx");
  const ModelResource *model = resources.GetModel(handle);

  ASSERT_TRUE(handle.IsValid()) << resources.GetLastError();
  ASSERT_NE(model, nullptr);
  EXPECT_TRUE(model->IsLoaded());
  EXPECT_FALSE(model->GetNodes().empty());
  EXPECT_FALSE(model->GetSceneRootNodes().empty());
  ASSERT_FALSE(model->GetMeshes().empty());
  EXPECT_GT(model->GetMeshes().front().GetVertexCount(), 0u);
  EXPECT_GT(model->GetMeshes().front().GetIndexCount(), 0u);
  EXPECT_TRUE(model->GetMeshes().front().HasBounds());
  EXPECT_TRUE(model->HasBounds());
}

TEST(ResourceManagerTest, ModelLoadRoutesExtensionsCaseInsensitively) {
  const std::filesystem::path source = std::filesystem::path(__FILE__)
                                           .parent_path()
                                           .parent_path()
                                           .parent_path() /
                                       "examples" / "model_loading" /
                                       "cube.fbx";
  const std::filesystem::path root = std::filesystem::temp_directory_path() /
                                     "leisure_model_importer_case_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);
  std::filesystem::copy_file(source, root / "cube.FBX",
                             std::filesystem::copy_options::overwrite_existing);

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);
  const ModelResourceHandle handle = resources.LoadModel("game://cube.FBX");

  EXPECT_TRUE(handle.IsValid()) << resources.GetLastError();
  EXPECT_NE(resources.GetModel(handle), nullptr);
  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, ModelLoadImportsFBXAnimation) {
  const std::filesystem::path asset_root =
      std::filesystem::path(__FILE__).parent_path() / "assets" /
      "model_loading";
  ResourceLocator locator;
  ASSERT_TRUE(
      locator.Mount({"game", asset_root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle handle =
      resources.LoadModel("game://animated_cube.fbx");
  const ModelResource *model = resources.GetModel(handle);

  ASSERT_NE(model, nullptr) << resources.GetLastError();
  ASSERT_FALSE(model->GetAnimations().empty());
  const ModelAnimationClip &clip = model->GetAnimations().front();
  EXPECT_GT(clip.duration, 0.0f);
  ASSERT_FALSE(clip.channels.empty());
  EXPECT_FALSE(clip.channels.front().times.empty());
  EXPECT_EQ(clip.channels.front().times.size(),
            clip.channels.front().values.size());
}

TEST(SkeletalAnimatorTest, TranslationAmplitudeCanRemoveAuthoredRootMotion) {
  const std::filesystem::path asset_root =
      std::filesystem::path(__FILE__).parent_path() / "assets" /
      "model_loading";
  ResourceLocator locator;
  ASSERT_TRUE(
      locator.Mount({"game", asset_root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle handle =
      resources.LoadModel("game://animated_cube.fbx");
  const ModelResource *model = resources.GetModel(handle);
  ASSERT_NE(model, nullptr) << resources.GetLastError();
  ASSERT_FALSE(model->GetAnimations().empty());

  const ModelAnimationChannel *translation = nullptr;
  size_t sample_index = 0;
  float largest_motion_squared = 0.0f;
  for (const ModelAnimationChannel &channel :
       model->GetAnimations().front().channels) {
    if (channel.path != ModelAnimationPath::Translation ||
        channel.node_index >= model->GetNodes().size()) {
      continue;
    }
    const Vec3 rest =
        model->GetNodes()[channel.node_index].transform.translation;
    for (size_t i = 0; i < channel.values.size(); ++i) {
      const Vec3 offset = Vec3(channel.values[i]) - rest;
      const float motion_squared = Dot(offset, offset);
      if (motion_squared > largest_motion_squared) {
        translation = &channel;
        sample_index = i;
        largest_motion_squared = motion_squared;
      }
    }
  }
  ASSERT_NE(translation, nullptr);
  ASSERT_LT(sample_index, translation->times.size());
  ASSERT_GT(largest_motion_squared, 1.0e-6f);

  SkeletalAnimator animator(model);
  ASSERT_TRUE(animator.SetAnimation(0));
  animator.Seek(translation->times[sample_index]);
  const Mat4 authored =
      animator.GetNodeWorldTransform(translation->node_index);

  ASSERT_TRUE(animator.SetNodeTranslationAmplitude(
      translation->node_index, 0.0f));
  const Mat4 locked =
      animator.GetNodeWorldTransform(translation->node_index);
  const Vec3 authored_position = Vec3(authored[3]);
  const Vec3 locked_position = Vec3(locked[3]);
  EXPECT_GT(Length(authored_position - locked_position), 1.0e-4f);

  ASSERT_TRUE(animator.SetNodeTranslationAmplitude(
      translation->node_index, 1.0f));
  const Mat4 restored =
      animator.GetNodeWorldTransform(translation->node_index);
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 4; ++row) {
      EXPECT_NEAR(restored[column][row], authored[column][row], 1.0e-5f);
    }
  }
  EXPECT_FALSE(animator.SetNodeTranslationAmplitude(
      static_cast<uint32_t>(model->GetNodes().size()), 0.0f));
}

TEST(SkeletalAnimatorTest, LoopBlendClosesNonSeamlessPlaybackRange) {
  const std::filesystem::path asset_root =
      std::filesystem::path(__FILE__).parent_path() / "assets" /
      "model_loading";
  ResourceLocator locator;
  ASSERT_TRUE(
      locator.Mount({"game", asset_root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle handle =
      resources.LoadModel("game://animated_cube.fbx");
  const ModelResource *model = resources.GetModel(handle);
  ASSERT_NE(model, nullptr) << resources.GetLastError();
  ASSERT_FALSE(model->GetAnimations().empty());
  ASSERT_FALSE(model->GetNodes().empty());

  SkeletalAnimator animator(model);
  ASSERT_TRUE(animator.SetAnimation(0));
  animator.SetLooping(true);
  animator.SetSpeed(1.0f);
  animator.Seek(0.0f);
  const std::vector<Mat4> start = animator.GetNodeWorldTransforms();

  animator.Seek(animator.GetDuration());
  const std::vector<Mat4> authored_end = animator.GetNodeWorldTransforms();
  ASSERT_EQ(authored_end.size(), start.size());
  float authored_difference = 0.0f;
  for (size_t node = 0; node < start.size(); ++node) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) {
        authored_difference += std::abs(authored_end[node][column][row] -
                                        start[node][column][row]);
      }
    }
  }
  ASSERT_GT(authored_difference, 1.0e-3f);

  animator.SetLoopBlendDuration(0.25f);
  animator.Seek(animator.GetDuration());
  const std::vector<Mat4> blended_end = animator.GetNodeWorldTransforms();
  ASSERT_EQ(blended_end.size(), start.size());
  for (size_t node = 0; node < start.size(); ++node) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) {
        EXPECT_NEAR(blended_end[node][column][row],
                    start[node][column][row], 1.0e-5f);
      }
    }
  }
  EXPECT_FLOAT_EQ(animator.GetLoopBlendDuration(), 0.25f);

  animator.SetSpeed(-1.0f);
  animator.Seek(0.0f);
  const std::vector<Mat4> reverse_start = animator.GetNodeWorldTransforms();
  ASSERT_EQ(reverse_start.size(), authored_end.size());
  for (size_t node = 0; node < authored_end.size(); ++node) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) {
        EXPECT_NEAR(reverse_start[node][column][row],
                    authored_end[node][column][row], 1.0e-5f);
      }
    }
  }

  animator.SetLoopBlendDuration(
      std::numeric_limits<float>::quiet_NaN());
  EXPECT_FLOAT_EQ(animator.GetLoopBlendDuration(), 0.0f);
}

TEST(SkeletalAnimatorTest, RotationAmplitudeCanFreezeAuthoredMotion) {
  const std::filesystem::path asset_root =
      std::filesystem::path(__FILE__).parent_path() / "assets" /
      "model_loading";
  ResourceLocator locator;
  ASSERT_TRUE(
      locator.Mount({"game", asset_root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle handle =
      resources.LoadModel("game://animated_cube.fbx");
  const ModelResource *model = resources.GetModel(handle);
  ASSERT_NE(model, nullptr) << resources.GetLastError();
  ASSERT_FALSE(model->GetAnimations().empty());

  const ModelAnimationChannel *rotation = nullptr;
  for (const ModelAnimationChannel &channel :
       model->GetAnimations().front().channels) {
    if (channel.path == ModelAnimationPath::Rotation &&
        channel.node_index < model->GetNodes().size() &&
        !channel.times.empty()) {
      rotation = &channel;
      break;
    }
  }
  ASSERT_NE(rotation, nullptr);

  SkeletalAnimator animator(model);
  ASSERT_TRUE(animator.SetAnimation(0));
  animator.Seek(rotation->times.back());
  const Mat4 authored = animator.GetNodeWorldTransform(rotation->node_index);

  ASSERT_TRUE(
      animator.SetNodeRotationAmplitude(rotation->node_index, 0.0f));
  const Mat4 frozen = animator.GetNodeWorldTransform(rotation->node_index);
  float frozen_difference = 0.0f;
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 4; ++row) {
      frozen_difference +=
          std::abs(frozen[column][row] - authored[column][row]);
    }
  }
  EXPECT_GT(frozen_difference, 1.0e-3f);

  ASSERT_TRUE(
      animator.SetNodeRotationAmplitude(rotation->node_index, 1.0f));
  const Mat4 restored = animator.GetNodeWorldTransform(rotation->node_index);
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 4; ++row) {
      EXPECT_NEAR(restored[column][row], authored[column][row], 1.0e-5f);
    }
  }
}

TEST(ResourceManagerTest, ModelLoadImportsFBXSkinWeights) {
  const std::filesystem::path asset_root =
      std::filesystem::path(__FILE__).parent_path() / "assets" /
      "model_loading";
  ResourceLocator locator;
  ASSERT_TRUE(
      locator.Mount({"game", asset_root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ModelResourceHandle handle =
      resources.LoadModel("game://half_skinned.fbx");
  const ModelResource *model = resources.GetModel(handle);

  ASSERT_NE(model, nullptr) << resources.GetLastError();
  ASSERT_FALSE(model->GetSkins().empty());
  EXPECT_FALSE(model->GetSkins().front().joints.empty());
  EXPECT_EQ(model->GetSkins().front().joints.size(),
            model->GetSkins().front().inverse_bind_matrices.size());
  bool found_skin_weights = false;
  for (const Mesh &mesh : model->GetMeshes()) {
    found_skin_weights |= mesh.HasSkinningData();
  }
  EXPECT_TRUE(found_skin_weights);
  bool found_skinned_node = false;
  for (const ModelNodeData &node : model->GetNodes()) {
    found_skinned_node |= node.skin_index >= 0;
  }
  EXPECT_TRUE(found_skinned_node);
}

TEST(ResourceManagerTest, InvalidModelNodeTransformRollsBackEveryAttempt) {
  const auto root = std::filesystem::temp_directory_path() /
                    "leisure_resource_manager_invalid_node_transform_tests";
  std::filesystem::create_directories(root);
  WriteMinimalTriangleGLTFWithNormalizedTexcoords(
      root / "zero_scale.gltf",
      R"([{"children": [1]}, {"mesh": 0, "scale": [1, 0, 1]}])");
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);
  const auto handle = resources.LoadModel("game://zero_scale.gltf");
  ASSERT_TRUE(handle.IsValid()) << resources.GetLastError();
  const auto *model = resources.GetModel(handle);
  ASSERT_NE(model, nullptr);
  ASSERT_EQ(model->GetNodes().size(), 2u);
  Transform transform;
  ASSERT_FALSE(transform.SetLocalMatrix(model->GetNodes()[1].transform.ToMatrix()));

  Scene scene;
  const auto existing = scene.CreateNode("existing");
  RenderAssetManager assets(&resources, nullptr);
  ModelInstantiationOptions options;
  options.shader = ShaderHandle::FromParts(1, 1);
  for (int attempt = 0; attempt < 2; ++attempt) {
    const auto result = assets.InstantiateModel(&scene, handle, options);
    EXPECT_FALSE(result.GetRoot().IsValid());
    EXPECT_TRUE(result.GetNodes().empty());
    EXPECT_EQ(scene.GetNodeCount(), 1u);
    EXPECT_NE(scene.GetNode(existing), nullptr);
  }
  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, ModelInstantiationFailureRollsBackSceneNodes) {
  const std::filesystem::path asset_root =
      std::filesystem::path(__FILE__).parent_path() / "assets" /
      "model_loading";
  ResourceLocator locator;
  ASSERT_TRUE(
      locator.Mount({"game", asset_root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);
  const ModelResourceHandle handle =
      resources.LoadModel("game://half_skinned.fbx");
  ASSERT_TRUE(handle.IsValid()) << resources.GetLastError();

  Scene scene;
  RenderAssetManager assets(&resources, nullptr);
  ModelInstantiationOptions options;
  options.shader = ShaderHandle::FromParts(1, 1);
  const ModelInstantiationResult result =
      assets.InstantiateModel(&scene, handle, options);

  EXPECT_FALSE(result.GetRoot().IsValid());
  EXPECT_TRUE(result.IsEmpty());
  EXPECT_EQ(scene.GetNodeCount(), 0u);
}

TEST(ResourceManagerTest,
     EnvironmentLoadMissingFileReportsPathResolutionContext) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_missing_environment_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "environments");

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const EnvironmentMapResourceHandle environment =
      resources.LoadEnvironmentMap("game://environments/missing.hdr", 32);

  ASSERT_FALSE(environment.IsValid());
  ASSERT_EQ(resources.GetEnvironmentMap(environment), nullptr);
  ExpectMissingPathDiagnostics(resources.GetLastError(), root,
                               "game://environments/missing.hdr");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     EnvironmentLoadInvalidImageReportsPathResolutionContext) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_invalid_environment_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "environments");
  std::ofstream(root / "environments" / "broken.hdr") << "not an hdr image";

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const EnvironmentMapResourceHandle environment =
      resources.LoadEnvironmentMap("game://environments/broken.hdr", 32);

  ASSERT_FALSE(environment.IsValid());
  ASSERT_EQ(resources.GetEnvironmentMap(environment), nullptr);
  const std::string &error = resources.GetLastError();
  EXPECT_NE(error.find("Failed to load HDR/EXR environment map"),
            std::string::npos);
  ExpectExistingPathDiagnostics(error, root, "game://environments/broken.hdr");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, EnvironmentBakeFailureReportsPathResolutionContext) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      u8"leisure_resource_manager_environment_bake_光照 🐟";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "environments");
  WriteTinyHdr(root / "environments" / "valid.hdr");

  FakeRHIDevice device(RHIBackend::D3D12);
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ASSERT_TRUE(locator.Mount(
      {"engine", root / "engine", ResourceMountAccess::ReadOnly}));
  ResourceManager resources(&device, locator);

  const EnvironmentMapResourceHandle environment =
      resources.LoadEnvironmentMap("game://environments/valid.hdr", 32);

  ASSERT_FALSE(environment.IsValid());
  ASSERT_EQ(resources.GetEnvironmentMap(environment), nullptr);
  const std::string &error = resources.GetLastError();
  EXPECT_NE(error.find("Failed to bake IBL textures for environment map"),
            std::string::npos);
  ExpectExistingPathDiagnostics(error, root, "game://environments/valid.hdr");

  std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, FloatTextureUploadFormatPrefersRgba32Float) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::R32G32B32A32_SFLOAT);
  device.SetUploadable(RHIFormat::R16G16B16A16_SFLOAT);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseFloatTextureUploadFormat(&device);

  EXPECT_TRUE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R32G32B32A32_SFLOAT);
  EXPECT_EQ(choice.selected_format, RHIFormat::R32G32B32A32_SFLOAT);
}

TEST(ResourceManagerTest, FloatTextureUploadFormatFallsBackToRgba16Float) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::R16G16B16A16_SFLOAT);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseFloatTextureUploadFormat(&device);

  EXPECT_TRUE(choice.supported);
  EXPECT_TRUE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R32G32B32A32_SFLOAT);
  EXPECT_EQ(choice.selected_format, RHIFormat::R16G16B16A16_SFLOAT);
}

TEST(ResourceManagerTest, FloatTextureUploadFormatReportsUnsupported) {
  FakeRHIDevice device;

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseFloatTextureUploadFormat(&device);

  EXPECT_FALSE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R32G32B32A32_SFLOAT);
  EXPECT_EQ(choice.selected_format, RHIFormat::R32G32B32A32_SFLOAT);
}

TEST(ResourceManagerTest, FloatTextureUploadFormatRequiresTransferDst) {
  FakeRHIDevice device;
  device.SetSampledOnly(RHIFormat::R32G32B32A32_SFLOAT);
  device.SetSampledOnly(RHIFormat::R16G16B16A16_SFLOAT);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseFloatTextureUploadFormat(&device);

  EXPECT_FALSE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::R32G32B32A32_SFLOAT);
  EXPECT_EQ(choice.selected_format, RHIFormat::R32G32B32A32_SFLOAT);
}

TEST(ResourceManagerTest, KTX2UploadFormatPrefersRequestedFormat) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::BC7_SRGB_BLOCK);
  device.SetUploadable(RHIFormat::BC7_UNORM_BLOCK);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseKTX2UploadFormat(&device,
                                              RHIFormat::BC7_SRGB_BLOCK);

  EXPECT_TRUE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::BC7_SRGB_BLOCK);
  EXPECT_EQ(choice.selected_format, RHIFormat::BC7_SRGB_BLOCK);
}

TEST(ResourceManagerTest, KTX2UploadFormatFallsBackToLinearEquivalent) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::BC7_UNORM_BLOCK);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseKTX2UploadFormat(&device,
                                              RHIFormat::BC7_SRGB_BLOCK);

  EXPECT_TRUE(choice.supported);
  EXPECT_TRUE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::BC7_SRGB_BLOCK);
  EXPECT_EQ(choice.selected_format, RHIFormat::BC7_UNORM_BLOCK);
}

TEST(ResourceManagerTest, KTX2UploadFormatRequiresTransferDst) {
  FakeRHIDevice device;
  device.SetSampledOnly(RHIFormat::BC7_SRGB_BLOCK);
  device.SetSampledOnly(RHIFormat::BC7_UNORM_BLOCK);

  const ResourceManager::TextureUploadFormatChoice choice =
      ResourceManager::ChooseKTX2UploadFormat(&device,
                                              RHIFormat::BC7_SRGB_BLOCK);

  EXPECT_FALSE(choice.supported);
  EXPECT_FALSE(choice.used_fallback);
  EXPECT_EQ(choice.requested_format, RHIFormat::BC7_SRGB_BLOCK);
  EXPECT_EQ(choice.selected_format, RHIFormat::BC7_SRGB_BLOCK);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetPrefersUploadableASTC) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::ASTC_4x4_UNORM_BLOCK);
  device.SetUploadable(RHIFormat::ASTC_4x4_SRGB_BLOCK);
  device.SetUploadable(RHIFormat::BC7_UNORM_BLOCK);
  device.SetUploadable(RHIFormat::BC7_SRGB_BLOCK);

  const ResourceManager::KTX2TranscodeTargetChoice choice =
      ResourceManager::ChooseKTX2TranscodeTarget(&device);

  EXPECT_EQ(choice.target, ResourceManager::KTX2TranscodeTarget::ASTC_4x4_RGBA);
  EXPECT_STREQ(choice.name, "ASTC_4x4_RGBA");
  EXPECT_TRUE(choice.compressed);
  EXPECT_TRUE(choice.supported);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetSkipsSampledOnlyFormats) {
  FakeRHIDevice device;
  device.SetSampledOnly(RHIFormat::ASTC_4x4_UNORM_BLOCK);
  device.SetSampledOnly(RHIFormat::ASTC_4x4_SRGB_BLOCK);
  device.SetUploadable(RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK);
  device.SetUploadable(RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK);

  const ResourceManager::KTX2TranscodeTargetChoice choice =
      ResourceManager::ChooseKTX2TranscodeTarget(&device);

  EXPECT_EQ(choice.target, ResourceManager::KTX2TranscodeTarget::ETC2_RGBA);
  EXPECT_STREQ(choice.name, "ETC2_RGBA");
  EXPECT_TRUE(choice.compressed);
  EXPECT_TRUE(choice.supported);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetUsesLinearFallbackForSrgbVariant) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::BC7_UNORM_BLOCK);

  const ResourceManager::KTX2TranscodeTargetChoice choice =
      ResourceManager::ChooseKTX2TranscodeTarget(&device);

  EXPECT_EQ(choice.target, ResourceManager::KTX2TranscodeTarget::BC7_RGBA);
  EXPECT_STREQ(choice.name, "BC7_RGBA");
  EXPECT_TRUE(choice.compressed);
  EXPECT_TRUE(choice.supported);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetFallsBackToUploadableRGBA32) {
  FakeRHIDevice device;
  device.SetUploadable(RHIFormat::R8G8B8A8_UNORM);
  device.SetUploadable(RHIFormat::R8G8B8A8_SRGB);

  const ResourceManager::KTX2TranscodeTargetChoice choice =
      ResourceManager::ChooseKTX2TranscodeTarget(&device);

  EXPECT_EQ(choice.target, ResourceManager::KTX2TranscodeTarget::RGBA32);
  EXPECT_STREQ(choice.name, "RGBA32");
  EXPECT_FALSE(choice.compressed);
  EXPECT_TRUE(choice.supported);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetReportsUnsupportedFallback) {
  FakeRHIDevice device;

  const ResourceManager::KTX2TranscodeTargetChoice choice =
      ResourceManager::ChooseKTX2TranscodeTarget(&device);

  EXPECT_EQ(choice.target, ResourceManager::KTX2TranscodeTarget::RGBA32);
  EXPECT_STREQ(choice.name, "RGBA32");
  EXPECT_FALSE(choice.compressed);
  EXPECT_FALSE(choice.supported);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetRequiresUploadableRGBA32Fallback) {
  FakeRHIDevice device;
  device.SetSampledOnly(RHIFormat::R8G8B8A8_UNORM);
  device.SetSampledOnly(RHIFormat::R8G8B8A8_SRGB);

  const ResourceManager::KTX2TranscodeTargetChoice choice =
      ResourceManager::ChooseKTX2TranscodeTarget(&device);

  EXPECT_EQ(choice.target, ResourceManager::KTX2TranscodeTarget::RGBA32);
  EXPECT_STREQ(choice.name, "RGBA32");
  EXPECT_FALSE(choice.compressed);
  EXPECT_FALSE(choice.supported);
}

TEST(ResourceManagerTest, LocateDelegatesToLogicalResourceLocator) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() /
      "leisure_resource_manager_diagnostics_tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "textures");
  const std::filesystem::path texture = root / "textures" / "albedo.png";
  std::ofstream(texture.string()).put('x');

  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
  ResourceManager resources(nullptr, locator);

  const ResourceLocation resolution =
      resources.Locate("game://textures/albedo.png");

  EXPECT_TRUE(resolution.IsValid());
  EXPECT_TRUE(resolution.exists);
  EXPECT_EQ(resources.ResolvePhysicalPath("game://textures/albedo.png"),
            resolution.physical_path);

  std::filesystem::remove_all(root);
}

} // namespace
} // namespace leisure
