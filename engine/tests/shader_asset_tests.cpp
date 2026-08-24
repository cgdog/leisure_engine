#include <leisure/core/render_asset_manager.h>
#include <leisure/core/resource_locator.h>
#include <leisure/core/resource_manager.h>
#include "render/renderer_impl.h"
#include <leisure/render/shader_asset.h>
#include <leisure/render/post_process_asset.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <type_traits>

#include <gtest/gtest.h>

namespace leisure {
namespace {

static_assert(!std::is_same_v<MaterialParameters, PassParameters>);
static_assert(std::is_base_of_v<ShaderParameterBlock, MaterialParameters>);
static_assert(std::is_base_of_v<ShaderParameterBlock, PassParameters>);

template <typename T>
concept HasImplicitStringFloatSetter =
    requires(T &value, const std::string &name) { value.SetFloat(name, 1.0f); };
static_assert(!HasImplicitStringFloatSetter<Material>);
static_assert(!HasImplicitStringFloatSetter<MaterialInstance>);
static_assert(ParameterId::FromName("baseColor") ==
              ParameterId::FromName("baseColor"));
static_assert(ParameterId::FromName("baseColor") !=
              ParameterId::FromName("roughnessFactor"));

TEST(ShaderParameterBlockTest, ParameterIdUsesTheRuntimeLookupIndex) {
  constexpr ParameterId kStrength = ParameterId::FromName("strength");
  constexpr ParameterId kSource = ParameterId::FromName("gSource");
  constexpr ParameterId kData = ParameterId::FromName("gData");
  ShaderParameterBlock parameters;
  parameters.SetFloat(kStrength, 2.5f);
  parameters.SetTexture(kSource, TextureHandle::FromParts(17, 1));
  parameters.SetBuffer(kData, BufferHandle::FromParts(23, 1), 16, 64);

  ASSERT_NE(parameters.GetValue(kStrength), nullptr);
  EXPECT_EQ(parameters.GetValue(kStrength)->type, ShaderPropertyType::Float);
  EXPECT_EQ(parameters.GetTexture(kSource), TextureHandle::FromParts(17, 1));
  ASSERT_NE(parameters.GetBuffer(kData), nullptr);
  EXPECT_EQ(parameters.GetBuffer(kData)->buffer,
            BufferHandle::FromParts(23, 1));
  EXPECT_TRUE(parameters.GetValues().empty());
}

TEST(ShaderParameterBlockTest, StringBoundaryAlsoPopulatesParameterIdIndex) {
  ShaderParameterBlock parameters;
  parameters.SetVector4(leisure::ParameterId::Literal("baseColor"), Vec4(1.0f));
  parameters.SetTexture(leisure::ParameterId::Literal("gAlbedo"),
                        TextureHandle::FromParts(9, 1));

  EXPECT_NE(parameters.GetValue(ParameterId::FromName("baseColor")), nullptr);
  EXPECT_EQ(parameters.GetTexture(ParameterId::FromName("gAlbedo")),
            TextureHandle::FromParts(9, 1));
}

TEST(ShaderLifetimeTest, RetirementWaitsForEveryInFlightFrameSlot) {
  FrameSlotRetirement retirement(3);
  EXPECT_EQ(retirement.PendingCount(), 3u);
  EXPECT_FALSE(retirement.IsReady());

  retirement.Complete(1);
  EXPECT_EQ(retirement.PendingCount(), 2u);
  EXPECT_FALSE(retirement.IsReady());
  retirement.Complete(1);
  EXPECT_EQ(retirement.PendingCount(), 2u);

  retirement.Complete(0);
  EXPECT_FALSE(retirement.IsReady());
  retirement.Complete(99);
  EXPECT_FALSE(retirement.IsReady());
  retirement.Complete(2);
  EXPECT_EQ(retirement.PendingCount(), 0u);
  EXPECT_TRUE(retirement.IsReady());
}

TEST(ShaderLifetimeTest, NoInFlightSlotsCanRetireImmediately) {
  const FrameSlotRetirement retirement;
  EXPECT_TRUE(retirement.IsReady());
  EXPECT_EQ(retirement.PendingCount(), 0u);
}

class ShaderAssetTest : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("leisure_shader_asset_" +
             std::to_string(
                 std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_ / "shaders/stages");
    ASSERT_TRUE(locator_.Mount({"game", root_, ResourceMountAccess::ReadOnly}));
    Write("shaders/stages/basic.vert.slang", "// vertex");
    Write("shaders/stages/basic.frag.slang", "// fragment");
  }

  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  void Write(const std::filesystem::path &relative, std::string_view text) {
    const std::filesystem::path path = root_ / relative;
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path);
    ASSERT_TRUE(stream.good());
    stream << text;
  }

  std::filesystem::path root_;
  ResourceLocator locator_;
};

TEST_F(ShaderAssetTest, LoadsPropertiesKeywordsPassStateAndRelativeStages) {
  Write("shaders/basic.leshader", R"json(
{
  "name": "Game/Basic",
  "frame_inputs": ["scene_color", "scene_depth", "composited_scene_color"],
  "properties": {
    "baseColor": {"type": "vector4", "default": [1, 0.5, 0.25, 1]},
    "albedo": {"type": "texture2D", "default": "white"}
  },
  "keywords": ["USE_ALBEDO"],
  "passes": [
    {
      "name": "Forward",
      "type": "Forward",
      "vertex": {"source": "./stages/basic.vert.slang"},
      "fragment": {"source": "./stages/basic.frag.slang", "entry": "main"}
    }
  ]
}
)json");

  const ShaderAssetLoadResult result =
      LoadShaderAsset(locator_, "game://shaders/basic.leshader");

  ASSERT_TRUE(result) << result.message;
  EXPECT_EQ(result.identifier, "game://shaders/basic.leshader");
  EXPECT_EQ(result.desc.name, "Game/Basic");
  EXPECT_EQ(result.desc.required_frame_inputs,
            ShaderFrameInputBit(ShaderFrameInput::SceneColor) |
                ShaderFrameInputBit(ShaderFrameInput::SceneDepth) |
                ShaderFrameInputBit(ShaderFrameInput::CompositedSceneColor));
  ASSERT_EQ(result.desc.properties.size(), 2u);
  EXPECT_EQ(result.desc.properties[0].name, "albedo");
  EXPECT_EQ(result.desc.properties[0].type, ShaderPropertyType::Texture2D);
  EXPECT_EQ(result.desc.keywords, std::vector<std::string>{"USE_ALBEDO"});
  ASSERT_EQ(result.desc.passes.size(), 1u);
  const ShaderPassDesc &pass = result.desc.passes.front();
  EXPECT_EQ(pass.vertex.resource_identifier,
            "game://shaders/stages/basic.vert.slang");
  EXPECT_EQ(pass.fragment.resource_identifier,
            "game://shaders/stages/basic.frag.slang");
}

TEST_F(ShaderAssetTest, RejectsUnknownFrameInput) {
  Write("shaders/frame_input.leshader", R"json(
{
  "name": "Game/UnknownFrameInput",
  "frame_inputs": ["implicit_magic"],
  "passes": [{
    "name": "Forward",
    "type": "Forward",
    "vertex": {"source": "./stages/basic.vert.slang"}
  }]
}
)json");

  const ShaderAssetLoadResult result =
      LoadShaderAsset(locator_, "game://shaders/frame_input.leshader");

  EXPECT_FALSE(result);
  EXPECT_EQ(result.error, ShaderAssetError::InvalidSchema);
  EXPECT_NE(result.message.find("implicit_magic"), std::string::npos);
}

TEST_F(ShaderAssetTest, AutomaticallyReloadsStableDependencyChanges) {
  Write("shaders/stages/basic.vert.slang", R"slang(
struct VSInput { float3 position : POSITION; };
struct VSOutput { float4 position : SV_Position; };
[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    output.position = float4(input.position, 1.0);
    return output;
}
)slang");
  Write("shaders/stages/basic.frag.slang", R"slang(
#include "reload_color.slang"
struct PSInput { float4 position : SV_Position; };
[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    return ReloadColor();
}
)slang");
  Write("shaders/stages/reload_color.slang", R"slang(
float4 ReloadColor() { return float4(1.0, 0.0, 0.0, 1.0); }
)slang");
  Write("shaders/basic.leshader", R"json(
{
  "name": "Game/Reloadable",
  "passes": [{
    "name": "Forward",
    "type": "Forward",
    "vertex": {"source": "./stages/basic.vert.slang"},
    "fragment": {"source": "./stages/basic.frag.slang"}
  }]
}
)json");

  ResourceManager resources(nullptr, locator_);
  Renderer renderer(locator_);
  RenderAssetManager assets(&resources, &renderer);
  const ShaderHandle shader =
      assets.LoadShader("game://shaders/basic.leshader");
  ASSERT_NE(shader, INVALID_SHADER) << assets.GetLastShaderError();
  EXPECT_EQ(renderer.GetShaderVersion(shader), 1u);
  std::optional<ShaderReloadStatus> status =
      assets.GetShaderReloadStatus("game://shaders/basic.leshader");
  ASSERT_TRUE(status.has_value());
  EXPECT_EQ(status->state, ShaderReloadState::Idle);
  EXPECT_EQ(status->dependencies.size(), 4u);
  assets.SetShaderHotReloadConfig({
      .enabled = true,
      .poll_interval = std::chrono::milliseconds{0},
      .debounce = std::chrono::milliseconds{0},
  });

  Write("shaders/stages/reload_color.slang", R"slang(
float4 ReloadColor() { return float4(0.0, 1.0, 0.0, 1.0); }
// recursive include dependency changed
)slang");

  ShaderHotReloadResult first = assets.PollShaderHotReload();
  EXPECT_EQ(first.changed, 1u);
  EXPECT_EQ(first.reloaded, 0u);
  status = assets.GetShaderReloadStatus("game://shaders/basic.leshader");
  ASSERT_TRUE(status.has_value());
  EXPECT_EQ(status->state, ShaderReloadState::Pending);
  ShaderHotReloadResult second = assets.PollShaderHotReload();
  EXPECT_EQ(second.reloaded, 1u);
  EXPECT_EQ(second.failed, 0u);
  EXPECT_EQ(renderer.GetShaderVersion(shader), 2u);
  status = assets.GetShaderReloadStatus("game://shaders/basic.leshader");
  ASSERT_TRUE(status.has_value());
  EXPECT_EQ(status->state, ShaderReloadState::Reloaded);
  EXPECT_EQ(status->version, 2u);
  EXPECT_EQ(status->reload_count, 1u);
  EXPECT_EQ(status->failure_count, 0u);
}

TEST_F(ShaderAssetTest, FailedAutomaticReloadKeepsPreviousVersion) {
  Write("shaders/stages/basic.vert.slang", R"slang(
struct VSInput { float3 position : POSITION; };
struct VSOutput { float4 position : SV_Position; };
[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    output.position = float4(input.position, 1.0);
    return output;
}
)slang");
  Write("shaders/stages/basic.frag.slang", R"slang(
struct PSInput { float4 position : SV_Position; };
[shader("fragment")]
float4 main(PSInput input) : SV_Target0 { return 1.0; }
)slang");
  Write("shaders/basic.leshader", R"json(
{"name":"Game/Reloadable","passes":[{
  "name":"Forward","type":"Forward",
  "vertex":{"source":"./stages/basic.vert.slang"},
  "fragment":{"source":"./stages/basic.frag.slang"}
}]}
)json");

  ResourceManager resources(nullptr, locator_);
  Renderer renderer(locator_);
  RenderAssetManager assets(&resources, &renderer);
  const ShaderHandle shader =
      assets.LoadShader("game://shaders/basic.leshader");
  ASSERT_NE(shader, INVALID_SHADER) << assets.GetLastShaderError();
  assets.SetShaderHotReloadConfig({
      .enabled = true,
      .poll_interval = std::chrono::milliseconds{0},
      .debounce = std::chrono::milliseconds{0},
  });

  Write("shaders/basic.leshader", "{ invalid json and changed size");
  assets.PollShaderHotReload();
  const ShaderHotReloadResult failed = assets.PollShaderHotReload();
  EXPECT_EQ(failed.failed, 1u);
  EXPECT_EQ(failed.reloaded, 0u);
  EXPECT_EQ(renderer.GetShaderVersion(shader), 1u);
  ASSERT_NE(renderer.GetShaderDesc(shader), nullptr);
  EXPECT_EQ(renderer.GetShaderDesc(shader)->name, "Game/Reloadable");
  const std::optional<ShaderReloadStatus> status =
      assets.GetShaderReloadStatus("game://shaders/basic.leshader");
  ASSERT_TRUE(status.has_value());
  EXPECT_EQ(status->state, ShaderReloadState::Failed);
  EXPECT_EQ(status->version, 1u);
  EXPECT_EQ(status->failure_count, 1u);
  EXPECT_FALSE(status->last_error.empty());
}

TEST_F(ShaderAssetTest, RejectsRelativeReferenceThatEscapesMount) {
  Write("escape.leshader", R"json(
{
  "name": "Escape",
  "passes": [{
    "name": "Forward",
    "type": "Forward",
    "vertex": {"source": "./../outside.vert.slang"}
  }]
}
)json");

  const ShaderAssetLoadResult result =
      LoadShaderAsset(locator_, "game://escape.leshader");

  EXPECT_FALSE(result);
  EXPECT_EQ(result.error, ShaderAssetError::InvalidReference);
  EXPECT_NE(result.message.find("escapes mount"), std::string::npos);
}

TEST_F(ShaderAssetTest, RejectsUnknownSchemaMembers) {
  Write("shaders/unknown.leshader", R"json(
{
  "name": "Unknown",
  "unexpected": true,
  "passes": [{
    "name": "Forward",
    "type": "Forward",
    "vertex": {"source": "./stages/basic.vert.slang"}
  }]
}
)json");

  const ShaderAssetLoadResult result =
      LoadShaderAsset(locator_, "game://shaders/unknown.leshader");

  EXPECT_FALSE(result);
  EXPECT_EQ(result.error, ShaderAssetError::InvalidSchema);
  EXPECT_NE(result.message.find("unexpected"), std::string::npos);
}

TEST_F(ShaderAssetTest, RejectsRenderStateOwnedByShaderPass) {
  Write("shaders/state.leshader", R"json(
{
  "name": "StateMustBelongToMaterial",
  "passes": [{
    "name": "Forward",
    "type": "Forward",
    "vertex": {"source": "./stages/basic.vert.slang"},
    "state": {"polygon_mode": "Line"}
  }]
}
)json");

  const ShaderAssetLoadResult result =
      LoadShaderAsset(locator_, "game://shaders/state.leshader");
  EXPECT_FALSE(result);
  EXPECT_EQ(result.error, ShaderAssetError::InvalidSchema);
  EXPECT_NE(result.message.find("state"), std::string::npos);
}

TEST_F(ShaderAssetTest, RejectsMissingStageResourceWithLogicalDiagnostic) {
  Write("shaders/missing.leshader", R"json(
{
  "name": "Missing",
  "passes": [{
    "name": "Forward",
    "type": "Forward",
    "vertex": {"source": "./stages/missing.vert.slang"}
  }]
}
)json");

  const ShaderAssetLoadResult result =
      LoadShaderAsset(locator_, "game://shaders/missing.leshader");

  EXPECT_FALSE(result);
  EXPECT_EQ(result.error, ShaderAssetError::InvalidReference);
  EXPECT_NE(result.message.find("game://shaders/stages/missing.vert.slang"),
            std::string::npos);
  EXPECT_NE(result.message.find("missing"), std::string::npos);
}

TEST(ShaderPropertyLayoutTest, AcceptsPropertiesFoundAcrossPassLayouts) {
  ShaderDesc desc;
  desc.name = "Test/Reflected";
  desc.properties = {
      {.name = "roughness", .type = ShaderPropertyType::Float},
      {.name = "albedo", .type = ShaderPropertyType::Texture2D},
  };
  ShaderLayout forward;
  forward.push_constant_properties.push_back(
      {"roughness", ShaderPropertyType::Float, 0, 4});
  ShaderLayout depth;
  depth.descriptor_bindings.push_back({
      .name = "albedo",
      .binding = 0,
      .set = 1,
      .descriptor_type = RHIDescriptorType::CombinedImageSampler,
      .texture_dimension = ShaderTextureDimension::Texture2D,
  });

  std::string error;
  EXPECT_TRUE(ValidateShaderPropertyLayouts(desc, {forward, depth}, &error))
      << error;
}

TEST(ShaderPropertyLayoutTest, RejectsPushConstantTypeMismatch) {
  ShaderDesc desc;
  desc.name = "Test/Mismatch";
  desc.properties = {
      {.name = "roughness", .type = ShaderPropertyType::Vector4}};
  ShaderLayout layout;
  layout.push_constant_properties.push_back(
      {"roughness", ShaderPropertyType::Float, 0, 4});

  std::string error;
  EXPECT_FALSE(ValidateShaderPropertyLayouts(desc, {layout}, &error));
  EXPECT_NE(error.find("roughness"), std::string::npos);
  EXPECT_NE(error.find("push-constant"), std::string::npos);
}

TEST(ShaderPropertyLayoutTest, RejectsTextureDimensionMismatch) {
  ShaderDesc desc;
  desc.name = "Test/TextureMismatch";
  desc.properties = {
      {.name = "environment", .type = ShaderPropertyType::TextureCube}};
  ShaderLayout layout;
  layout.descriptor_bindings.push_back({
      .name = "environment",
      .descriptor_type = RHIDescriptorType::CombinedImageSampler,
      .texture_dimension = ShaderTextureDimension::Texture2D,
  });

  std::string error;
  EXPECT_FALSE(ValidateShaderPropertyLayouts(desc, {layout}, &error));
  EXPECT_NE(error.find("dimension"), std::string::npos);
}

TEST(ShaderPropertyLayoutTest, RejectsPropertyMissingFromEveryPass) {
  ShaderDesc desc;
  desc.name = "Test/Missing";
  desc.properties = {
      {.name = "missingValue", .type = ShaderPropertyType::Float}};

  std::string error;
  EXPECT_FALSE(ValidateShaderPropertyLayouts(desc, {ShaderLayout{}}, &error));
  EXPECT_NE(error.find("not found"), std::string::npos);
}

TEST(ShaderMaterialParameterTest, AcceptsMatchingDeclaredParameters) {
  ShaderDesc desc;
  desc.name = "Test/Material";
  desc.properties = {
      {.name = "roughness", .type = ShaderPropertyType::Float},
      {.name = "albedo", .type = ShaderPropertyType::Texture2D},
  };
  MaterialParameters parameters;
  parameters.SetFloat(leisure::ParameterId::Literal("roughness"), 0.5f);
  parameters.SetTexture(leisure::ParameterId::Literal("albedo"),
                        TextureHandle::FromParts(7, 1));

  std::string error;
  EXPECT_TRUE(ValidateShaderMaterialParameters(desc, parameters, &error))
      << error;
}

TEST(ShaderMaterialParameterTest, RejectsUnknownAndMismatchedParameters) {
  ShaderDesc desc;
  desc.name = "Test/Material";
  desc.properties = {{.name = "roughness", .type = ShaderPropertyType::Float}};
  MaterialParameters unknown;
  unknown.SetFloat(leisure::ParameterId::Literal("typo"), 0.5f);
  std::string error;
  EXPECT_FALSE(ValidateShaderMaterialParameters(desc, unknown, &error));
  EXPECT_NE(error.find("typo"), std::string::npos);

  MaterialParameters mismatch;
  mismatch.SetVector4(leisure::ParameterId::Literal("roughness"), Vec4(1.0f));
  error.clear();
  EXPECT_FALSE(ValidateShaderMaterialParameters(desc, mismatch, &error));
  EXPECT_NE(error.find("type"), std::string::npos);
}

TEST_F(ShaderAssetTest, ValidatesRecursiveIncludesInsideMount) {
  Write("shaders/stages/common/math.slang",
        "float Identity(float x) { return x; }");
  Write("shaders/stages/common/material.slang", "#include \"math.slang\"\n");
  Write("shaders/stages/with_include.vert.slang",
        "#include \"common/material.slang\"\n");

  const ShaderDependencyValidationResult result =
      ValidateShaderSourceDependencies(
          locator_, "game://shaders/stages/with_include.vert.slang");

  ASSERT_TRUE(result) << result.message;
  EXPECT_EQ(result.dependencies.size(), 2u);
  EXPECT_NE(std::find(result.dependencies.begin(), result.dependencies.end(),
                      "game://shaders/stages/common/math.slang"),
            result.dependencies.end());
}

TEST_F(ShaderAssetTest, RejectsIncludeThatEscapesMount) {
  Write("shaders/stages/escape.vert.slang",
        "#include \"../../../outside.slang\"\n");

  const ShaderDependencyValidationResult result =
      ValidateShaderSourceDependencies(
          locator_, "game://shaders/stages/escape.vert.slang");

  EXPECT_FALSE(result);
  EXPECT_EQ(result.error, ShaderAssetError::InvalidReference);
  EXPECT_NE(result.message.find("escapes mount"), std::string::npos);
  EXPECT_NE(result.message.find(":1"), std::string::npos);
}

TEST_F(ShaderAssetTest, RejectsAbsoluteAndLogicalIncludes) {
  Write("shaders/stages/absolute.vert.slang",
        "#include \"/tmp/outside.slang\"\n");
  ShaderDependencyValidationResult result = ValidateShaderSourceDependencies(
      locator_, "game://shaders/stages/absolute.vert.slang");
  EXPECT_FALSE(result);
  EXPECT_NE(result.message.find("must be relative"), std::string::npos);

  Write("shaders/stages/logical.vert.slang",
        "#include \"game://shaders/shared.slang\"\n");
  result = ValidateShaderSourceDependencies(
      locator_, "game://shaders/stages/logical.vert.slang");
  EXPECT_FALSE(result);
  EXPECT_NE(result.message.find("must be relative"), std::string::npos);
}

TEST_F(ShaderAssetTest, HandlesIncludeCyclesWithoutRecursingForever) {
  Write("shaders/stages/a.slang", "#include \"b.slang\"\n");
  Write("shaders/stages/b.slang", "#include \"a.slang\"\n");

  const ShaderDependencyValidationResult result =
      ValidateShaderSourceDependencies(locator_,
                                       "game://shaders/stages/a.slang");

  ASSERT_TRUE(result) << result.message;
  EXPECT_EQ(result.dependencies.size(), 2u);
}

TEST_F(ShaderAssetTest, RejectsMacroBasedIncludePaths) {
  Write("shaders/stages/macro.vert.slang",
        "#define SHARED \"../../../outside.slang\"\n"
        "#include SHARED\n");

  const ShaderDependencyValidationResult result =
      ValidateShaderSourceDependencies(
          locator_, "game://shaders/stages/macro.vert.slang");

  EXPECT_FALSE(result);
  EXPECT_EQ(result.error, ShaderAssetError::InvalidReference);
  EXPECT_NE(result.message.find("literal relative path"), std::string::npos);
}

TEST_F(ShaderAssetTest, LoadsVersionedPostProcessStackAsset) {
  Write("shaders/test.lepostprocess", R"json({
    "version": 1,
    "bloom": {"mipCount": 6, "resolutionScale": 0.5, "intensity": 1.2},
    "vignette": {"enabled": false},
    "toneMapping": {"exposure": 1.4, "operator": "reinhard"},
    "effects": [{
      "id": "custom.chromatic",
      "name": "Chromatic Aberration",
      "shader": "engine://shaders/post_processing/custom.frag.slang",
      "domain": "afterToneMap",
      "runAfter": ["custom.previous"],
      "parameters": {"strength": 0.25, "enabled": true, "offset": [1.0, 2.0]}
    }]
  })json");
  const PostProcessAssetLoadResult loaded = LoadPostProcessStackAsset(
      locator_, "game://shaders/test.lepostprocess");
  ASSERT_TRUE(loaded) << loaded.message;
  EXPECT_EQ(loaded.asset.bloom.mip_count, 6u);
  EXPECT_FLOAT_EQ(loaded.asset.bloom.resolution_scale, 0.5f);
  EXPECT_FALSE(loaded.asset.vignette.enabled);
  EXPECT_EQ(loaded.asset.tone_mapping.operator_type,
            ToneMappingOperator::Reinhard);
  ASSERT_EQ(loaded.asset.effects.size(), 1u);
  const auto &effect = loaded.asset.effects.front();
  EXPECT_EQ(effect.metadata.id, "custom.chromatic");
  EXPECT_EQ(effect.metadata.domain, PostProcessDomain::AfterToneMap);
  EXPECT_EQ(effect.metadata.run_after,
            std::vector<std::string>{"custom.previous"});
  EXPECT_NE(effect.parameters.GetValue("strength"), nullptr);
  EXPECT_NE(effect.parameters.GetValue("enabled"), nullptr);
  EXPECT_NE(effect.parameters.GetValue("offset"), nullptr);
}

TEST_F(ShaderAssetTest, RejectsInvalidPostProcessEffectAssetSchema) {
  Write("shaders/bad.lepostprocess", R"json({
    "version": 1,
    "effects": [
      {"id":"duplicate", "shader":"a", "domain":"hdr"},
      {"id":"duplicate", "shader":"b", "domain":"unknown"}
    ]
  })json");
  const PostProcessAssetLoadResult loaded = LoadPostProcessStackAsset(
      locator_, "game://shaders/bad.lepostprocess");
  EXPECT_FALSE(loaded);
  EXPECT_EQ(loaded.error, PostProcessAssetError::InvalidSchema);
}

TEST_F(ShaderAssetTest, RejectsMalformedPostProcessAssetJson) {
  Write("shaders/malformed.lepostprocess", "{ not valid json");

  const PostProcessAssetLoadResult loaded = LoadPostProcessStackAsset(
      locator_, "game://shaders/malformed.lepostprocess");

  EXPECT_FALSE(loaded);
  EXPECT_EQ(loaded.error, PostProcessAssetError::InvalidJson);
  EXPECT_FALSE(loaded.message.empty());
}

TEST(ShaderKeywordVariantTest, CanonicalizesOrderAndBuildsStableKey) {
  std::vector<std::string> first;
  std::vector<std::string> second;
  std::string error;
  ASSERT_TRUE(NormalizeShaderKeywords({"NORMAL_MAP", "ALPHA_TEST"},
                                      {"NORMAL_MAP", "ALPHA_TEST"}, &first,
                                      &error))
      << error;
  ASSERT_TRUE(NormalizeShaderKeywords({"NORMAL_MAP", "ALPHA_TEST"},
                                      {"ALPHA_TEST", "NORMAL_MAP"}, &second,
                                      &error))
      << error;
  EXPECT_EQ(first, second);
  EXPECT_EQ(BuildShaderKeywordVariantKey(first),
            BuildShaderKeywordVariantKey(second));
}

TEST(ShaderKeywordVariantTest, RejectsDuplicateAndUndeclaredKeywords) {
  std::vector<std::string> normalized;
  std::string error;
  EXPECT_FALSE(NormalizeShaderKeywords(
      {"NORMAL_MAP"}, {"NORMAL_MAP", "NORMAL_MAP"}, &normalized, &error));
  EXPECT_NE(error.find("duplicates"), std::string::npos);

  EXPECT_FALSE(NormalizeShaderKeywords({"NORMAL_MAP"}, {"ALPHA_TEST"},
                                       &normalized, &error));
  EXPECT_NE(error.find("does not declare"), std::string::npos);
}

TEST(ShaderKeywordVariantTest, LengthPrefixesPreventConcatenationCollisions) {
  EXPECT_NE(BuildShaderKeywordVariantKey({"AB", "C"}),
            BuildShaderKeywordVariantKey({"A", "BC"}));
}

TEST(MaterialSchemaMigrationTest, PreservesResetsAddsAndRemovesParameters) {
  ShaderDesc desc;
  desc.name = "Test/Migrated";
  desc.properties = {
      {.name = "kept",
       .type = ShaderPropertyType::Float,
       .default_value = 1.0f},
      {.name = "changed",
       .type = ShaderPropertyType::Int,
       .default_value = int32_t{7}},
      {.name = "added",
       .type = ShaderPropertyType::Vector4,
       .default_value = Vec4(0.25f)},
      {.name = "albedo", .type = ShaderPropertyType::Texture2D},
  };
  MaterialParameters source;
  source.SetFloat(leisure::ParameterId::Literal("kept"), 3.0f);
  source.SetFloat(leisure::ParameterId::Literal("changed"), 9.0f);
  source.SetInt(leisure::ParameterId::Literal("removed"), 4);
  source.SetTexture(leisure::ParameterId::Literal("albedo"),
                    TextureHandle::FromParts(42, 1));
  source.SetTexture(leisure::ParameterId::Literal("removedTexture"),
                    TextureHandle::FromParts(84, 1));
  source.SetBuffer(leisure::ParameterId::Literal("gSkinning"),
                   BufferHandle::FromParts(12, 1), 16, 32);

  MaterialParameters migrated;
  MaterialSchemaMigrationReport report;
  std::string diagnostic;
  ASSERT_TRUE(MigrateShaderMaterialParameters(desc, source, &migrated, &report,
                                              &diagnostic));
  EXPECT_EQ(report.preserved, 2u);
  EXPECT_EQ(report.defaults_added, 2u);
  EXPECT_EQ(report.type_resets, 1u);
  EXPECT_EQ(report.removed, 2u);
  EXPECT_TRUE(report.Changed());
  EXPECT_TRUE(report.IsLossy());
  ASSERT_NE(migrated.GetValue("kept"), nullptr);
  EXPECT_EQ(migrated.GetValue("kept")->type, ShaderPropertyType::Float);
  ASSERT_NE(migrated.GetValue("changed"), nullptr);
  EXPECT_EQ(migrated.GetValue("changed")->type, ShaderPropertyType::Int);
  EXPECT_EQ(migrated.GetTexture("albedo"), TextureHandle::FromParts(42, 1));
  EXPECT_EQ(migrated.GetValue("removed"), nullptr);
  EXPECT_EQ(migrated.GetTexture("removedTexture"), INVALID_TEXTURE);
  ASSERT_NE(migrated.GetBuffers().find("gSkinning"),
            migrated.GetBuffers().end());
  EXPECT_NE(diagnostic.find("type_resets=1"), std::string::npos);
}

TEST(SpecializedPBRMaterialTest, RefractionUsesOnlyItsDeclaredSchema) {
  PBRRefractionMaterialDesc material_desc;
  material_desc.base.use_albedo_texture = true;
  material_desc.base.use_normal_texture = true;
  material_desc.base.use_ibl = true;
  const Material material = CreatePBRRefractionMaterial(material_desc);

  EXPECT_EQ(material.GetParameters().GetValuesById().size(), 6u);
  EXPECT_NE(material.GetParameters().GetValue("baseColorFactor"), nullptr);
  EXPECT_NE(material.GetParameters().GetValue("metallicFactor"), nullptr);
  EXPECT_NE(material.GetParameters().GetValue("roughnessFactor"), nullptr);
  EXPECT_NE(material.GetParameters().GetValue("useIBL"), nullptr);
  EXPECT_NE(material.GetParameters().GetValue("refractionTintStrength"),
            nullptr);
  EXPECT_NE(material.GetParameters().GetValue("refractionParams"), nullptr);
  EXPECT_EQ(material.GetParameters().GetValue("useAlbedoTexture"), nullptr);
  EXPECT_EQ(material.GetParameters().GetValue("useNormalTexture"), nullptr);
}

TEST(SpecializedPBRMaterialTest, ScatteringUsesOnlyItsDeclaredSchema) {
  PBRScatteringMaterialDesc material_desc;
  material_desc.base.use_metallic_roughness_texture = true;
  material_desc.base.use_occlusion_texture = true;
  const Material material = CreatePBRScatteringMaterial(material_desc);

  EXPECT_EQ(material.GetParameters().GetValuesById().size(), 6u);
  EXPECT_NE(material.GetParameters().GetValue("baseColorFactor"), nullptr);
  EXPECT_NE(material.GetParameters().GetValue("metallicFactor"), nullptr);
  EXPECT_NE(material.GetParameters().GetValue("roughnessFactor"), nullptr);
  EXPECT_NE(material.GetParameters().GetValue("useIBL"), nullptr);
  EXPECT_NE(material.GetParameters().GetValue("scatteringColorStrength"),
            nullptr);
  EXPECT_NE(material.GetParameters().GetValue("scatteringParams"), nullptr);
  EXPECT_EQ(material.GetParameters().GetValue(
                "useMetallicRoughnessTexture"),
            nullptr);
  EXPECT_EQ(material.GetParameters().GetValue("useOcclusionTexture"),
            nullptr);
}

TEST(MaterialSchemaMigrationTest, DefaultsOnlyMigrationIsNotLossy) {
  MaterialSchemaMigrationReport report;
  report.defaults_added = 3;

  EXPECT_TRUE(report.Changed());
  EXPECT_FALSE(report.IsLossy());
}

TEST(MaterialSchemaMigrationTest, EmptySchemaPreservesOpenParameterSet) {
  ShaderDesc desc;
  desc.name = "Test/Open";
  MaterialParameters source;
  source.SetFloat(leisure::ParameterId::Literal("custom"), 2.0f);
  source.SetTexture(leisure::ParameterId::Literal("customTexture"),
                    TextureHandle::FromParts(5, 1));
  MaterialParameters migrated;
  MaterialSchemaMigrationReport report;
  ASSERT_TRUE(
      MigrateShaderMaterialParameters(desc, source, &migrated, &report));
  EXPECT_FALSE(report.Changed());
  EXPECT_NE(migrated.GetValue("custom"), nullptr);
  EXPECT_EQ(migrated.GetTexture("customTexture"),
            TextureHandle::FromParts(5, 1));
}

TEST(MaterialSchemaMigrationTest, SparseOverridesNeverMaterializeDefaults) {
  ShaderDesc desc;
  desc.name = "Test/Overrides";
  desc.properties = {
      {.name = "kept",
       .type = ShaderPropertyType::Float,
       .default_value = 1.0f},
      {.name = "wrong",
       .type = ShaderPropertyType::Int,
       .default_value = int32_t{3}},
      {.name = "notOverridden",
       .type = ShaderPropertyType::Vector4,
       .default_value = Vec4(1.0f)},
  };
  MaterialParameters source;
  source.SetFloat(leisure::ParameterId::Literal("kept"), 2.0f);
  source.SetFloat(leisure::ParameterId::Literal("wrong"), 2.0f);
  source.SetInt(leisure::ParameterId::Literal("removed"), 4);
  MaterialParameters migrated;
  MaterialSchemaMigrationReport report;
  ASSERT_TRUE(MigrateShaderMaterialOverrides(desc, source, &migrated, &report));
  EXPECT_NE(migrated.GetValue("kept"), nullptr);
  EXPECT_EQ(migrated.GetValue("wrong"), nullptr);
  EXPECT_EQ(migrated.GetValue("removed"), nullptr);
  EXPECT_EQ(migrated.GetValue("notOverridden"), nullptr);
  EXPECT_EQ(report.preserved, 1u);
  EXPECT_EQ(report.type_resets, 1u);
  EXPECT_EQ(report.removed, 1u);
  EXPECT_EQ(report.defaults_added, 0u);
}

TEST(BuiltinErrorShaderTest, ProvidesForwardAndGBufferFallbackPasses) {
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount(
      {"engine", std::filesystem::path(LEISURE_TEST_SOURCE_DIR) / "engine",
       ResourceMountAccess::ReadOnly}));
  const ShaderAssetLoadResult result =
      LoadShaderAsset(locator, "engine://shaders/error.leshader");
  ASSERT_TRUE(result) << result.message;
  EXPECT_EQ(result.desc.name, "Builtin/Error");
  ASSERT_EQ(result.desc.passes.size(), 2u);
  EXPECT_EQ(result.desc.passes[0].type, ShaderPassType::Forward);
  EXPECT_EQ(result.desc.passes[1].type, ShaderPassType::GBuffer);
  EXPECT_TRUE(ValidateShaderSourceDependencies(
      locator, result.desc.passes[0].vertex.resource_identifier));
  EXPECT_TRUE(ValidateShaderSourceDependencies(
      locator, result.desc.passes[0].fragment.resource_identifier));
  EXPECT_TRUE(ValidateShaderSourceDependencies(
      locator, result.desc.passes[1].fragment.resource_identifier));
}

TEST(BuiltinShaderSchemaTest, SimpleColorDeclaresItsCompleteMaterialInterface) {
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount(
      {"engine", std::filesystem::path(LEISURE_TEST_SOURCE_DIR) / "engine",
       ResourceMountAccess::ReadOnly}));
  const ShaderAssetLoadResult loaded =
      LoadShaderAsset(locator, "engine://shaders/simple_color.leshader");
  ASSERT_TRUE(loaded) << loaded.message;
  EXPECT_EQ(loaded.desc.properties.size(), 6u);
  Renderer renderer(locator);
  EXPECT_NE(renderer.CreateShader(loaded.desc), INVALID_SHADER);
}

TEST(BuiltinShaderSchemaTest, AllBuiltinShaderAssetsMatchReflection) {
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount(
      {"engine", std::filesystem::path(LEISURE_TEST_SOURCE_DIR) / "engine",
       ResourceMountAccess::ReadOnly}));
  const std::vector<std::string> assets = {
      "error.leshader",
      "pbr.leshader",
      "simple_color.leshader",
      "skybox.leshader",
  };
  Renderer renderer(locator);
  for (const std::string &asset : assets) {
    const std::string identifier = "engine://shaders/" + asset;
    const ShaderAssetLoadResult loaded = LoadShaderAsset(locator, identifier);
    ASSERT_TRUE(loaded) << identifier << ": " << loaded.message;
    EXPECT_NE(renderer.CreateShader(loaded.desc), INVALID_SHADER) << identifier;
  }
}

TEST(BuiltinShaderSchemaTest, SkyboxShaderContainsNoMaterialRenderState) {
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount(
      {"engine", std::filesystem::path(LEISURE_TEST_SOURCE_DIR) / "engine",
       ResourceMountAccess::ReadOnly}));
  const ShaderAssetLoadResult loaded =
      LoadShaderAsset(locator, "engine://shaders/skybox.leshader");
  ASSERT_TRUE(loaded) << loaded.message;
  ASSERT_EQ(loaded.desc.passes.size(), 1u);
  Material skybox;
  RenderState &state = skybox.GetRenderState();
  state.render_queue = RenderQueue::Skybox;
  state.depth_compare_op = DepthCompareOp::LessOrEqual;
  state.depth_write_enable = false;
  EXPECT_EQ(state.render_queue, RenderQueue::Skybox);
  EXPECT_TRUE(state.depth_test_enable);
  EXPECT_EQ(state.depth_compare_op, DepthCompareOp::LessOrEqual);
  EXPECT_FALSE(state.depth_write_enable);
  EXPECT_LT(RenderQueueOrder(RenderQueue::Opaque),
            RenderQueueOrder(RenderQueue::Skybox));
  EXPECT_LT(RenderQueueOrder(RenderQueue::Skybox),
            RenderQueueOrder(RenderQueue::Transparent));
  EXPECT_EQ(ResolveRenderQueue(RenderQueue::Skybox, false),
            RenderQueue::Skybox);
  EXPECT_EQ(ResolveRenderQueue(RenderQueue::Opaque, true),
            RenderQueue::Transparent);
}

TEST(PipelineVariantKeyTest, DistinguishesEveryCompatibilityDimension) {
  PipelineVariantKey base;
  base.color_attachment_format = RHIFormat::R16G16B16A16_SFLOAT;
  base.color_attachment_count = 2;
  base.depth_attachment_format = RHIFormat::D32_SFLOAT;
  base.vertex_bindings = {{0, 32, InputRate::Vertex}};
  base.vertex_attributes = {{.location = 0,
                             .semantic = RHIVertexSemantic::Position,
                             .binding = 0,
                             .offset = 0,
                             .format = RHIFormat::R32G32B32_SFLOAT}};
  base.sample_count = 1;
  base.backend_compatibility_bits = 1;

  std::unordered_map<PipelineVariantKey, int, PipelineVariantKeyHash> keys;
  keys.emplace(base, 0);
  auto add_mutation = [&](auto mutate) {
    PipelineVariantKey changed = base;
    mutate(&changed);
    EXPECT_NE(changed, base);
    keys.emplace(std::move(changed), static_cast<int>(keys.size()));
  };
  add_mutation([](PipelineVariantKey *key) {
    key->color_attachment_format = RHIFormat::B8G8R8A8_SRGB;
  });
  add_mutation(
      [](PipelineVariantKey *key) { key->color_attachment_count = 3; });
  add_mutation([](PipelineVariantKey *key) {
    key->depth_attachment_format = RHIFormat::Undefined;
  });
  add_mutation(
      [](PipelineVariantKey *key) { key->vertex_bindings[0].stride = 48; });
  add_mutation(
      [](PipelineVariantKey *key) { key->vertex_attributes[0].offset = 16; });
  add_mutation([](PipelineVariantKey *key) { key->sample_count = 4; });
  add_mutation(
      [](PipelineVariantKey *key) { key->backend_compatibility_bits = 2; });
  add_mutation([](PipelineVariantKey *key) {
    key->render_state.polygon_mode = PolygonMode::Line;
  });

  EXPECT_EQ(keys.size(), 9u);
  EXPECT_EQ(keys.find(base)->second, 0);
  EXPECT_EQ(PipelineVariantKeyHash{}(base),
            PipelineVariantKeyHash{}(PipelineVariantKey(base)));
}

TEST(BuiltinShaderSchemaTest, MaterialResourceMigratesPersistentlyOnReload) {
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount(
      {"engine", std::filesystem::path(LEISURE_TEST_SOURCE_DIR) / "engine",
       ResourceMountAccess::ReadOnly}));
  const ShaderAssetLoadResult loaded =
      LoadShaderAsset(locator, "engine://shaders/simple_color.leshader");
  ASSERT_TRUE(loaded) << loaded.message;
  Renderer renderer(locator);
  const ShaderHandle shader = renderer.CreateShader(loaded.desc);
  ASSERT_NE(shader, INVALID_SHADER);

  Material material;
  material.SetShader(shader);
  material.SetVector4(leisure::ParameterId::Literal("baseColor"), Vec4(0.5f));
  const MaterialHandle material_handle =
      renderer.CreateMaterialResource(material);
  ASSERT_NE(material_handle, INVALID_MATERIAL);
  Material *stored = renderer.GetMaterialResource(material_handle);
  ASSERT_NE(stored, nullptr);
  EXPECT_EQ(stored->GetShaderVersion(), 1u);
  EXPECT_NE(stored->GetParameters().GetValue("roughnessFactor"), nullptr);

  stored->SetInt(leisure::ParameterId::Literal("roughnessFactor"), 9);
  stored->SetFloat(leisure::ParameterId::Literal("removedValue"), 1.0f);
  stored->EnableKeyword("REMOVED_KEYWORD");
  ASSERT_TRUE(renderer.ReloadShader(shader, loaded.desc));
  stored = renderer.GetMaterialResource(material_handle);
  ASSERT_NE(stored, nullptr);
  EXPECT_EQ(stored->GetShaderVersion(), 2u);
  ASSERT_NE(stored->GetParameters().GetValue("roughnessFactor"), nullptr);
  EXPECT_EQ(stored->GetParameters().GetValue("roughnessFactor")->type,
            ShaderPropertyType::Float);
  EXPECT_EQ(stored->GetParameters().GetValue("removedValue"), nullptr);
  EXPECT_FALSE(stored->IsKeywordEnabled("REMOVED_KEYWORD"));
}

TEST(BuiltinShaderSchemaTest, MaterialInstancesResolveSparseParentOverrides) {
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount(
      {"engine", std::filesystem::path(LEISURE_TEST_SOURCE_DIR) / "engine",
       ResourceMountAccess::ReadOnly}));
  ShaderAssetLoadResult loaded =
      LoadShaderAsset(locator, "engine://shaders/simple_color.leshader");
  ASSERT_TRUE(loaded) << loaded.message;
  loaded.desc.keywords.push_back("USE_DETAIL");
  Renderer renderer(locator);
  const ShaderHandle shader = renderer.CreateShader(loaded.desc);
  ASSERT_NE(shader, INVALID_SHADER);

  Material base;
  base.SetShader(shader);
  base.SetVector4(leisure::ParameterId::Literal("baseColor"), Vec4(1.0f));
  base.EnableKeyword("USE_DETAIL");
  base.GetRenderState().polygon_mode = PolygonMode::Line;
  base.SetTransparentPriority(4);
  const MaterialHandle base_handle = renderer.CreateMaterialResource(base);
  ASSERT_NE(base_handle, INVALID_MATERIAL);

  MaterialInstance first(base_handle);
  first.SetVector4(leisure::ParameterId::Literal("baseColor"), Vec4(0.25f));
  first.DisableKeyword("USE_DETAIL");
  RenderState first_state = base.GetRenderState();
  first_state.blend_enable = true;
  first_state.render_queue = RenderQueue::Transparent;
  first.SetRenderState(first_state);
  first.SetTransparentPriority(12);
  const MaterialHandle first_handle =
      renderer.CreateMaterialInstanceResource(first);
  ASSERT_NE(first_handle, INVALID_MATERIAL);

  MaterialInstance second(first_handle);
  second.SetFloat(leisure::ParameterId::Literal("roughnessFactor"), 0.2f);
  const MaterialHandle second_handle =
      renderer.CreateMaterialInstanceResource(second);
  ASSERT_NE(second_handle, INVALID_MATERIAL);

  Material resolved;
  ASSERT_TRUE(renderer.ResolveMaterialResource(second_handle, &resolved));
  EXPECT_EQ(resolved.GetShader(), shader);
  EXPECT_FALSE(resolved.IsKeywordEnabled("USE_DETAIL"));
  ASSERT_NE(resolved.GetParameters().GetValue("baseColor"), nullptr);
  ASSERT_NE(resolved.GetParameters().GetValue("roughnessFactor"), nullptr);
  EXPECT_EQ(resolved.GetShaderVersion(), 1u);
  EXPECT_EQ(resolved.GetRenderState(), first_state);
  EXPECT_EQ(resolved.GetTransparentPriority(), 12);

  MaterialInstance cycle = first;
  cycle.SetParent(second_handle);
  EXPECT_FALSE(renderer.UpdateMaterialInstanceResource(first_handle, cycle));
  EXPECT_TRUE(renderer.ResolveMaterialResource(first_handle, &resolved));
}

TEST(TransparentOrderingTest, PriorityThenDistanceThenSubmissionIsStable) {
  EXPECT_TRUE(TransparentDrawOrderBefore(0, 1.0f, 8, 4, 100.0f, 0));
  EXPECT_FALSE(TransparentDrawOrderBefore(4, 100.0f, 0, 0, 1.0f, 8));
  EXPECT_TRUE(TransparentDrawOrderBefore(4, 25.0f, 9, 4, 16.0f, 0));
  EXPECT_FALSE(TransparentDrawOrderBefore(4, 16.0f, 0, 4, 25.0f, 9));
  EXPECT_TRUE(TransparentDrawOrderBefore(4, 25.0f, 2, 4, 25.0f, 3));
  EXPECT_TRUE(TransparentPriorityFrameInputsAdmit(false, false));
  EXPECT_TRUE(TransparentPriorityFrameInputsAdmit(true, false));
  EXPECT_TRUE(TransparentPriorityFrameInputsAdmit(false, true));
  EXPECT_FALSE(TransparentPriorityFrameInputsAdmit(true, true));

}

TEST(BuiltinErrorShaderTest, ReloadPreservesHandleAndAdvancesVersion) {
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount(
      {"engine", std::filesystem::path(LEISURE_TEST_SOURCE_DIR) / "engine",
       ResourceMountAccess::ReadOnly}));
  const ShaderAssetLoadResult loaded =
      LoadShaderAsset(locator, "engine://shaders/error.leshader");
  ASSERT_TRUE(loaded) << loaded.message;

  Renderer renderer(locator);
  const ShaderHandle handle = renderer.CreateShader(loaded.desc);
  ASSERT_NE(handle, INVALID_SHADER);
  EXPECT_EQ(renderer.GetShaderVersion(handle), 1u);

  ShaderDesc replacement = loaded.desc;
  replacement.name = "Builtin/ErrorReloaded";
  ASSERT_TRUE(renderer.ReloadShader(handle, replacement));
  EXPECT_EQ(renderer.GetShaderVersion(handle), 2u);
  ASSERT_NE(renderer.GetShaderDesc(handle), nullptr);
  EXPECT_EQ(renderer.GetShaderDesc(handle)->name, "Builtin/ErrorReloaded");

  ShaderDesc invalid = replacement;
  invalid.passes.push_back(invalid.passes.front());
  EXPECT_FALSE(renderer.ReloadShader(handle, invalid));
  EXPECT_EQ(renderer.GetShaderVersion(handle), 2u);
  EXPECT_EQ(renderer.GetShaderDesc(handle)->name, "Builtin/ErrorReloaded");
}

} // namespace
} // namespace leisure
