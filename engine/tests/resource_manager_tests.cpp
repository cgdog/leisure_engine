#include <leisure/core/resource_manager.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <utility>

#include <gtest/gtest.h>

namespace leisure {
namespace {

class FakeRHIDevice final : public IRHIDevice {
public:
    explicit FakeRHIDevice(RHIBackend backend = RHIBackend::Vulkan)
        : backend_(backend) {}

    bool Initialize() override { return true; }
    RHIBackend GetBackend() const override { return backend_; }
    void WaitIdle() override {}
    std::string GetDeviceName() const override { return "Fake RHI Device"; }
    uint32_t GetGraphicsQueueFamilyIndex() const override { return 0; }
    bool SupportsTextureFormat(RHITextureFormat format) const override {
        return HasTextureFormatFeatures(
            GetTextureFormatFeatures(format),
            TextureFormatFeature(RHITextureFormatFeature::Sampled));
    }
    RHITextureFormatFeatureFlags GetTextureFormatFeatures(
        RHITextureFormat format) const override {
        auto iter = format_features_.find(format);
        return iter != format_features_.end() ? iter->second : 0u;
    }
    RHIBackendCapabilities GetCapabilities() const override { return {}; }
    std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer() override {
        return nullptr;
    }
    std::unique_ptr<IRenderer> CreateRenderer() override { return nullptr; }

    void SetUploadable(RHITextureFormat format) {
        format_features_[format] =
            TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::TransferDst);
    }

    void SetSampledOnly(RHITextureFormat format) {
        format_features_[format] =
            TextureFormatFeature(RHITextureFormatFeature::Sampled);
    }

private:
    RHIBackend backend_ = RHIBackend::Vulkan;
    std::unordered_map<RHITextureFormat, RHITextureFormatFeatureFlags>
        format_features_;
};

void WriteTinyBmp(const std::filesystem::path& path) {
    constexpr std::array<unsigned char, 58> kBmp = {
        0x42, 0x4d, 0x3a, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x36, 0x00, 0x00, 0x00, 0x28, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x20, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x13, 0x0b,
        0x00, 0x00, 0x13, 0x0b, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0xff,
        0xff, 0xff,
    };
    std::ofstream file(path, std::ios::binary);
    file.write(
        reinterpret_cast<const char*>(kBmp.data()),
        static_cast<std::streamsize>(kBmp.size()));
}

void WriteTinyHdr(const std::filesystem::path& path) {
    const char header[] =
        "#?RADIANCE\n"
        "FORMAT=32-bit_rle_rgbe\n"
        "\n"
        "-Y 1 +X 1\n";
    constexpr unsigned char kPixel[] = {128, 128, 128, 129};
    std::ofstream file(path, std::ios::binary);
    file.write(header, static_cast<std::streamsize>(sizeof(header) - 1));
    file.write(
        reinterpret_cast<const char*>(kPixel),
        static_cast<std::streamsize>(sizeof(kPixel)));
}

void WriteMinimalTriangleGLTFWithInvalidTextureSource(
    const std::filesystem::path& path) {
    const std::filesystem::path buffer_path = path.parent_path() / "mesh.bin";
    {
        std::ofstream buffer(buffer_path, std::ios::binary);
        const float positions[] = {
            0.0f, 0.0f, 0.0f,
            1.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f,
        };
        const uint16_t indices[] = {0, 1, 2};
        buffer.write(
            reinterpret_cast<const char*>(positions),
            static_cast<std::streamsize>(sizeof(positions)));
        buffer.write(
            reinterpret_cast<const char*>(indices),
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

void ExpectMissingPathDiagnostics(const std::string& error,
                                  const std::filesystem::path& root,
                                  const std::string& requested_path) {
    const std::string relative_path =
        requested_path.substr(requested_path.find("://") + 3);
    const std::string normalized_root =
        std::filesystem::weakly_canonical(root).string();
    const std::string expected_resolved =
        std::filesystem::weakly_canonical(root / relative_path).string();
    EXPECT_NE(error.find("resource '" + requested_path + "'"),
              std::string::npos);
    EXPECT_NE(error.find("resolved '" + expected_resolved + "'"),
              std::string::npos);
    EXPECT_NE(error.find("mount '" + normalized_root + "'"),
              std::string::npos);
    EXPECT_NE(error.find("(missing)"), std::string::npos);
}

void ExpectExistingPathDiagnostics(const std::string& error,
                                   const std::filesystem::path& root,
                                   const std::string& requested_path) {
    const std::string relative_path =
        requested_path.substr(requested_path.find("://") + 3);
    const std::string normalized_root =
        std::filesystem::weakly_canonical(root).string();
    const std::string expected_resolved =
        std::filesystem::weakly_canonical(root / relative_path).string();
    EXPECT_NE(error.find("resource '" + requested_path + "'"),
              std::string::npos);
    EXPECT_NE(error.find("resolved '" + expected_resolved + "'"),
              std::string::npos);
    EXPECT_NE(error.find("mount '" + normalized_root + "'"),
              std::string::npos);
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
    const std::string resolved_path =
        "/assets/textures/albedo.png#custom";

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
    device.SetUploadable(RHITextureFormat::R8G8B8A8_SRGB);
    device.SetUploadable(RHITextureFormat::R8G8B8A8_UNORM);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseTextureUploadFormat(&device, true);

    EXPECT_TRUE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::R8G8B8A8_SRGB);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R8G8B8A8_SRGB);
}

TEST(ResourceManagerTest, TextureUploadFormatFallsBackFromSrgbToUnorm) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::R8G8B8A8_UNORM);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseTextureUploadFormat(&device, true);

    EXPECT_TRUE(choice.supported);
    EXPECT_TRUE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::R8G8B8A8_SRGB);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R8G8B8A8_UNORM);
}

TEST(ResourceManagerTest, TextureUploadFormatKeepsLinearUnorm) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::R8G8B8A8_UNORM);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseTextureUploadFormat(&device, false);

    EXPECT_TRUE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::R8G8B8A8_UNORM);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R8G8B8A8_UNORM);
}

TEST(ResourceManagerTest, TextureUploadFormatReportsUnsupported) {
    FakeRHIDevice device;

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseTextureUploadFormat(&device, true);

    EXPECT_FALSE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::R8G8B8A8_SRGB);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R8G8B8A8_SRGB);
}

TEST(ResourceManagerTest, TextureUploadFormatRequiresTransferDst) {
    FakeRHIDevice device;
    device.SetSampledOnly(RHITextureFormat::R8G8B8A8_SRGB);
    device.SetSampledOnly(RHITextureFormat::R8G8B8A8_UNORM);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseTextureUploadFormat(&device, true);

    EXPECT_FALSE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::R8G8B8A8_SRGB);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R8G8B8A8_SRGB);
}

TEST(ResourceManagerTest, TextureLoadUnsupportedFormatReportsFeatureNames) {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        "leisure_resource_manager_texture_diagnostics_tests";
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
    const std::string& error = resources.GetLastError();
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
    device.SetUploadable(RHITextureFormat::R8G8B8A8_SRGB);
    device.SetUploadable(RHITextureFormat::R8G8B8A8_UNORM);

    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
    ResourceManager resources(&device, locator);

    const TextureResourceHandle texture =
        resources.LoadTexture("game://textures/albedo.bmp", true);

    ASSERT_FALSE(texture.IsValid());
    ASSERT_EQ(resources.GetTexture(texture), nullptr);
    const std::string& error = resources.GetLastError();
    EXPECT_NE(error.find("Failed to create GPU texture for image"),
              std::string::npos);
    ExpectExistingPathDiagnostics(error, root, "game://textures/albedo.bmp");

    std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     TextureLoadMissingFileReportsPathResolutionContext) {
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
    ExpectMissingPathDiagnostics(
        resources.GetLastError(), root, "game://textures/missing.png");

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
    ExpectMissingPathDiagnostics(
        resources.GetLastError(), root, "game://meshes/missing.obj");

    std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, MeshResourceHandlesCacheAndInvalidateOnClear) {
    ResourceLocator locator;
    ResourceManager resources(nullptr, locator);

    const MeshResourceHandle cube = resources.CreateProceduralMesh("cube");
    ASSERT_TRUE(cube.IsValid());
    const Mesh* cube_mesh = resources.GetMesh(cube);
    ASSERT_NE(cube_mesh, nullptr);
    EXPECT_EQ(cube_mesh->GetVertexCount(), 24u);
    EXPECT_EQ(cube_mesh->GetIndexCount(), 36u);

    const MeshResourceHandle cached_cube =
        resources.CreateProceduralMesh("cube");
    EXPECT_EQ(cube, cached_cube);
    EXPECT_EQ(resources.GetMesh(cached_cube), cube_mesh);

    resources.ClearCache();
    EXPECT_EQ(resources.GetMesh(cube), nullptr);

    const MeshResourceHandle reloaded_cube =
        resources.CreateProceduralMesh("cube");
    ASSERT_TRUE(reloaded_cube.IsValid());
    EXPECT_NE(reloaded_cube, cube);
    EXPECT_NE(resources.GetMesh(reloaded_cube), nullptr);
}

TEST(ResourceManagerTest, GLTFLoadMissingFileReportsPathResolutionContext) {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        "leisure_resource_manager_missing_gltf_diagnostics_tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "models");

    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
    ResourceManager resources(nullptr, locator);

    const GLTFModelResourceHandle model =
        resources.LoadGLTF("game://models/missing.glb");

    ASSERT_FALSE(model.IsValid());
    ASSERT_EQ(resources.GetGLTFModel(model), nullptr);
    ExpectMissingPathDiagnostics(
        resources.GetLastError(), root, "game://models/missing.glb");

    std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     GLTFLoadInvalidFileReportsPathResolutionContext) {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        "leisure_resource_manager_invalid_gltf_diagnostics_tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "models");
    std::ofstream(root / "models" / "broken.gltf")
        << "{ not valid gltf json";

    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
    ResourceManager resources(nullptr, locator);

    const GLTFModelResourceHandle model =
        resources.LoadGLTF("game://models/broken.gltf");

    ASSERT_FALSE(model.IsValid());
    ASSERT_EQ(resources.GetGLTFModel(model), nullptr);
    const std::string& error = resources.GetLastError();
    EXPECT_NE(error.find("glTF parse failed"), std::string::npos);
    ExpectExistingPathDiagnostics(error, root, "game://models/broken.gltf");

    std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     GLTFLoadInvalidTextureSourceReportsSubresourceDiagnostic) {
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

    const GLTFModelResourceHandle model_handle =
        resources.LoadGLTF("game://models/invalid_texture_source.gltf");
    const GLTFModel* model = resources.GetGLTFModel(model_handle);

    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->IsLoaded());
    EXPECT_TRUE(resources.GetLastError().empty());
    EXPECT_TRUE(model->GetTextures().empty());
    EXPECT_EQ(resources.GetTextureCount(), 0u);
    ASSERT_TRUE(model->HasSubresourceDiagnostics());
    ASSERT_EQ(model->GetSubresourceDiagnostics().size(), 1u);
    const GLTFSubresourceDiagnostic& diagnostic =
        model->GetSubresourceDiagnostics()[0];
    EXPECT_EQ(diagnostic.kind, "texture");
    EXPECT_EQ(diagnostic.source_index, 0);
    EXPECT_TRUE(diagnostic.uri.empty());
    EXPECT_TRUE(diagnostic.resolved_path.empty());
    EXPECT_NE(diagnostic.detail.find("invalid image source 12"),
              std::string::npos);

    const GLTFModelResourceHandle cached_handle =
        resources.LoadGLTF("game://models/invalid_texture_source.gltf");
    EXPECT_EQ(cached_handle, model_handle);
    EXPECT_EQ(resources.GetGLTFModel(cached_handle), model);

    resources.ClearCache();
    EXPECT_EQ(resources.GetGLTFModel(model_handle), nullptr);

    const GLTFModelResourceHandle reloaded_handle =
        resources.LoadGLTF("game://models/invalid_texture_source.gltf");
    ASSERT_TRUE(reloaded_handle.IsValid());
    EXPECT_NE(reloaded_handle, model_handle);
    const GLTFModel* reloaded_model =
        resources.GetGLTFModel(reloaded_handle);
    ASSERT_NE(reloaded_model, nullptr);
    EXPECT_TRUE(reloaded_model->GetTextures().empty());
    EXPECT_EQ(resources.GetTextureCount(), 0u);

    std::filesystem::remove_all(root);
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
    ExpectMissingPathDiagnostics(
        resources.GetLastError(), root, "game://environments/missing.hdr");

    std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     EnvironmentLoadInvalidImageReportsPathResolutionContext) {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        "leisure_resource_manager_invalid_environment_diagnostics_tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "environments");
    std::ofstream(root / "environments" / "broken.hdr")
        << "not an hdr image";

    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount({"game", root, ResourceMountAccess::ReadOnly}));
    ResourceManager resources(nullptr, locator);

    const EnvironmentMapResourceHandle environment =
        resources.LoadEnvironmentMap("game://environments/broken.hdr", 32);

    ASSERT_FALSE(environment.IsValid());
    ASSERT_EQ(resources.GetEnvironmentMap(environment), nullptr);
    const std::string& error = resources.GetLastError();
    EXPECT_NE(error.find("Failed to load HDR/EXR environment map"),
              std::string::npos);
    ExpectExistingPathDiagnostics(error, root, "game://environments/broken.hdr");

    std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest,
     EnvironmentBakeFailureReportsPathResolutionContext) {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        "leisure_resource_manager_environment_bake_diagnostics_tests";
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
    const std::string& error = resources.GetLastError();
    EXPECT_NE(error.find("Failed to bake IBL textures for environment map"),
              std::string::npos);
    ExpectExistingPathDiagnostics(error, root, "game://environments/valid.hdr");

    std::filesystem::remove_all(root);
}

TEST(ResourceManagerTest, FloatTextureUploadFormatPrefersRgba32Float) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::R32G32B32A32_SFLOAT);
    device.SetUploadable(RHITextureFormat::R16G16B16A16_SFLOAT);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseFloatTextureUploadFormat(&device);

    EXPECT_TRUE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format,
              RHITextureFormat::R32G32B32A32_SFLOAT);
    EXPECT_EQ(choice.selected_format,
              RHITextureFormat::R32G32B32A32_SFLOAT);
}

TEST(ResourceManagerTest, FloatTextureUploadFormatFallsBackToRgba16Float) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::R16G16B16A16_SFLOAT);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseFloatTextureUploadFormat(&device);

    EXPECT_TRUE(choice.supported);
    EXPECT_TRUE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format,
              RHITextureFormat::R32G32B32A32_SFLOAT);
    EXPECT_EQ(choice.selected_format,
              RHITextureFormat::R16G16B16A16_SFLOAT);
}

TEST(ResourceManagerTest, FloatTextureUploadFormatReportsUnsupported) {
    FakeRHIDevice device;

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseFloatTextureUploadFormat(&device);

    EXPECT_FALSE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format,
              RHITextureFormat::R32G32B32A32_SFLOAT);
    EXPECT_EQ(choice.selected_format,
              RHITextureFormat::R32G32B32A32_SFLOAT);
}

TEST(ResourceManagerTest, FloatTextureUploadFormatRequiresTransferDst) {
    FakeRHIDevice device;
    device.SetSampledOnly(RHITextureFormat::R32G32B32A32_SFLOAT);
    device.SetSampledOnly(RHITextureFormat::R16G16B16A16_SFLOAT);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseFloatTextureUploadFormat(&device);

    EXPECT_FALSE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format,
              RHITextureFormat::R32G32B32A32_SFLOAT);
    EXPECT_EQ(choice.selected_format,
              RHITextureFormat::R32G32B32A32_SFLOAT);
}

TEST(ResourceManagerTest, KTX2UploadFormatPrefersRequestedFormat) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::BC7_SRGB_BLOCK);
    device.SetUploadable(RHITextureFormat::BC7_UNORM_BLOCK);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseKTX2UploadFormat(
            &device, RHITextureFormat::BC7_SRGB_BLOCK);

    EXPECT_TRUE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::BC7_SRGB_BLOCK);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::BC7_SRGB_BLOCK);
}

TEST(ResourceManagerTest, KTX2UploadFormatFallsBackToLinearEquivalent) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::BC7_UNORM_BLOCK);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseKTX2UploadFormat(
            &device, RHITextureFormat::BC7_SRGB_BLOCK);

    EXPECT_TRUE(choice.supported);
    EXPECT_TRUE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::BC7_SRGB_BLOCK);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::BC7_UNORM_BLOCK);
}

TEST(ResourceManagerTest, KTX2UploadFormatRequiresTransferDst) {
    FakeRHIDevice device;
    device.SetSampledOnly(RHITextureFormat::BC7_SRGB_BLOCK);
    device.SetSampledOnly(RHITextureFormat::BC7_UNORM_BLOCK);

    const ResourceManager::TextureUploadFormatChoice choice =
        ResourceManager::ChooseKTX2UploadFormat(
            &device, RHITextureFormat::BC7_SRGB_BLOCK);

    EXPECT_FALSE(choice.supported);
    EXPECT_FALSE(choice.used_fallback);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::BC7_SRGB_BLOCK);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::BC7_SRGB_BLOCK);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetPrefersUploadableASTC) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::ASTC_4x4_UNORM_BLOCK);
    device.SetUploadable(RHITextureFormat::ASTC_4x4_SRGB_BLOCK);
    device.SetUploadable(RHITextureFormat::BC7_UNORM_BLOCK);
    device.SetUploadable(RHITextureFormat::BC7_SRGB_BLOCK);

    const ResourceManager::KTX2TranscodeTargetChoice choice =
        ResourceManager::ChooseKTX2TranscodeTarget(&device);

    EXPECT_EQ(choice.target,
              ResourceManager::KTX2TranscodeTarget::ASTC_4x4_RGBA);
    EXPECT_STREQ(choice.name, "ASTC_4x4_RGBA");
    EXPECT_TRUE(choice.compressed);
    EXPECT_TRUE(choice.supported);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetSkipsSampledOnlyFormats) {
    FakeRHIDevice device;
    device.SetSampledOnly(RHITextureFormat::ASTC_4x4_UNORM_BLOCK);
    device.SetSampledOnly(RHITextureFormat::ASTC_4x4_SRGB_BLOCK);
    device.SetUploadable(RHITextureFormat::ETC2_R8G8B8A8_UNORM_BLOCK);
    device.SetUploadable(RHITextureFormat::ETC2_R8G8B8A8_SRGB_BLOCK);

    const ResourceManager::KTX2TranscodeTargetChoice choice =
        ResourceManager::ChooseKTX2TranscodeTarget(&device);

    EXPECT_EQ(choice.target, ResourceManager::KTX2TranscodeTarget::ETC2_RGBA);
    EXPECT_STREQ(choice.name, "ETC2_RGBA");
    EXPECT_TRUE(choice.compressed);
    EXPECT_TRUE(choice.supported);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetUsesLinearFallbackForSrgbVariant) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::BC7_UNORM_BLOCK);

    const ResourceManager::KTX2TranscodeTargetChoice choice =
        ResourceManager::ChooseKTX2TranscodeTarget(&device);

    EXPECT_EQ(choice.target, ResourceManager::KTX2TranscodeTarget::BC7_RGBA);
    EXPECT_STREQ(choice.name, "BC7_RGBA");
    EXPECT_TRUE(choice.compressed);
    EXPECT_TRUE(choice.supported);
}

TEST(ResourceManagerTest, KTX2TranscodeTargetFallsBackToUploadableRGBA32) {
    FakeRHIDevice device;
    device.SetUploadable(RHITextureFormat::R8G8B8A8_UNORM);
    device.SetUploadable(RHITextureFormat::R8G8B8A8_SRGB);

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
    device.SetSampledOnly(RHITextureFormat::R8G8B8A8_UNORM);
    device.SetSampledOnly(RHITextureFormat::R8G8B8A8_SRGB);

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

}  // namespace
}  // namespace leisure
