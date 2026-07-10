#include <leisure/editor/asset_diagnostics.h>

#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

EditorAssetRecord MakeShaderAssetRecord(std::filesystem::path path) {
    EditorAssetRecord asset;
    asset.relative_path = "shaders/broken.slang";
    asset.absolute_path = std::move(path);
    asset.type = EditorAssetType::Shader;
    return asset;
}

}  // namespace

TEST(AssetDiagnosticsTest, BuildsLogicalResourceResolutionDetail) {
    ResourceLocation resolution;
    resolution.identifier = "game://textures/missing.png";
    resolution.scheme = "game";
    resolution.mount_root = "/project/assets";
    resolution.physical_path = "/project/assets/textures/missing.png";
    resolution.error = ResourceLocationError::None;

    const std::string detail = BuildAssetResolutionDetail(resolution);

    EXPECT_NE(detail.find("resource 'game://textures/missing.png'"),
              std::string::npos);
    EXPECT_NE(detail.find("scheme 'game'"),
              std::string::npos);
    EXPECT_NE(detail.find("mount '/project/assets'"),
              std::string::npos);
    EXPECT_NE(detail.find("(missing)"), std::string::npos);
}

TEST(AssetDiagnosticsTest, BuildsShaderReflectionFailureDetail) {
    const EditorAssetRecord shader =
        MakeShaderAssetRecord("/project/assets/shaders/broken.slang");

    const std::string detail =
        BuildShaderReflectionFailureDetail(shader, "main");

    EXPECT_NE(detail.find("Unable to reflect entry point 'main'"),
              std::string::npos);
    EXPECT_NE(detail.find("Failed to load"), std::string::npos);
    EXPECT_NE(detail.find("/project/assets/shaders/broken.slang"),
              std::string::npos);
    EXPECT_NE(detail.find("Shader reflection failed"), std::string::npos);
    EXPECT_NE(detail.find("Target exists: no"), std::string::npos);
}

}  // namespace leisure::editor
