#include <leisure/editor/editor_viewport_drop.h>

#include <gtest/gtest.h>

namespace leisure::editor {

TEST(EditorViewportDropTest, MapsSupportedAssetTypesToViewportActions) {
    EXPECT_EQ(DecideEditorViewportAssetDrop(EditorAssetType::GLTF).action,
              EditorViewportAssetDropAction::CreateGltfEntity);
    EXPECT_EQ(
        DecideEditorViewportAssetDrop(EditorAssetType::Texture).action,
        EditorViewportAssetDropAction::ApplyTextureToSelection);
    EXPECT_EQ(
        DecideEditorViewportAssetDrop(EditorAssetType::Material).action,
        EditorViewportAssetDropAction::ApplyMaterialToSelection);
    EXPECT_EQ(
        DecideEditorViewportAssetDrop(EditorAssetType::Environment).action,
        EditorViewportAssetDropAction::ApplyEnvironment);
    EXPECT_EQ(DecideEditorViewportAssetDrop(EditorAssetType::Scene).action,
              EditorViewportAssetDropAction::LoadScene);

    EXPECT_TRUE(DecideEditorViewportAssetDrop(EditorAssetType::GLTF)
                    .supported);
    EXPECT_TRUE(DecideEditorViewportAssetDrop(EditorAssetType::Texture)
                    .supported);
    EXPECT_TRUE(DecideEditorViewportAssetDrop(EditorAssetType::Material)
                    .supported);
    EXPECT_TRUE(DecideEditorViewportAssetDrop(EditorAssetType::Environment)
                    .supported);
    EXPECT_TRUE(DecideEditorViewportAssetDrop(EditorAssetType::Scene)
                    .supported);
}

TEST(EditorViewportDropTest, RejectsUnsupportedAssetTypes) {
    const EditorViewportAssetDropDecision shader_decision =
        DecideEditorViewportAssetDrop(EditorAssetType::Shader);
    EXPECT_FALSE(shader_decision.supported);
    EXPECT_EQ(shader_decision.action, EditorViewportAssetDropAction::None);
    EXPECT_EQ(shader_decision.unavailable_reason,
              "Viewport drop is not implemented for this asset type");
    EXPECT_FALSE(DecideEditorViewportAssetDrop(
        EditorAssetType::ShaderSource).supported);

    const EditorViewportAssetDropDecision unknown_decision =
        DecideEditorViewportAssetDrop(EditorAssetType::Unknown);
    EXPECT_FALSE(unknown_decision.supported);
    EXPECT_EQ(unknown_decision.action, EditorViewportAssetDropAction::None);
}

TEST(EditorViewportDropTest, NamesViewportDropActions) {
    EXPECT_EQ(EditorViewportAssetDropActionName(
                  EditorViewportAssetDropAction::None),
              "None");
    EXPECT_EQ(EditorViewportAssetDropActionName(
                  EditorViewportAssetDropAction::CreateGltfEntity),
              "Create glTF Entity");
    EXPECT_EQ(EditorViewportAssetDropActionName(
                  EditorViewportAssetDropAction::ApplyTextureToSelection),
              "Apply Texture to Selection");
    EXPECT_EQ(EditorViewportAssetDropActionName(
                  EditorViewportAssetDropAction::ApplyMaterialToSelection),
              "Apply Material to Selection");
    EXPECT_EQ(EditorViewportAssetDropActionName(
                  EditorViewportAssetDropAction::ApplyEnvironment),
              "Apply Environment");
    EXPECT_EQ(EditorViewportAssetDropActionName(
                  EditorViewportAssetDropAction::LoadScene),
              "Load Scene");
    EXPECT_EQ(EditorViewportAssetDropActionName(
                  static_cast<EditorViewportAssetDropAction>(999)),
              "Unknown");
}

}  // namespace leisure::editor
