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

TEST(AssetDiagnosticsTest, JoinsSearchPaths) {
    EXPECT_EQ(JoinAssetSearchPaths({}), "<none>");
    EXPECT_EQ(
        JoinAssetSearchPaths({"assets", "engine/shaders"}),
        "assets, engine/shaders");
}

TEST(AssetDiagnosticsTest, BuildsResolutionDetailWithSearchPaths) {
    ResourcePathResolution resolution;
    resolution.input_path = "textures/missing.png";
    resolution.resolved_path = "/project/assets/textures/missing.png";
    resolution.matched_search_path = "/project/assets";
    resolution.source = ResourcePathResolutionSource::MissingSearchPath;
    resolution.exists = false;
    resolution.inside_search_path = true;

    const std::string detail =
        BuildAssetResolutionDetail(resolution, "/project/assets");

    EXPECT_NE(detail.find("requested 'textures/missing.png'"),
              std::string::npos);
    EXPECT_NE(detail.find("source missing under search path"),
              std::string::npos);
    EXPECT_NE(detail.find("exists no"), std::string::npos);
    EXPECT_NE(detail.find("search paths: /project/assets"),
              std::string::npos);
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
