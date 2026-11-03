#include "leisure/core/gaussian_asset.h"
#include "leisure/render/render_graph.h"
#include "leisure/scene/gaussian_splat_component.h"
#include "leisure/scene/scene.h"
#include <algorithm>
#include <bit>
#include <fstream>
#include <gtest/gtest.h>
#include <numeric>

namespace leisure {
namespace {
class GaussianTests : public ::testing::Test {
protected:
  std::filesystem::path path;
  void SetUp() override {
    path = std::filesystem::temp_directory_path() /
           std::filesystem::path(u8"leisure_高斯_test.ply");
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }
  std::vector<std::pair<std::string, float>> Fields(uint32_t degree = 0) {
    std::vector<std::pair<std::string, float>> f = {
        {"x", 1},
        {"y", 2},
        {"z", -3},
        {"scale_0", 0},
        {"scale_1", float(std::log(2.0))},
        {"scale_2", 0},
        {"rot_0", 2},
        {"rot_1", 0},
        {"rot_2", 0},
        {"rot_3", 0},
        {"opacity", 0},
        {"f_dc_0", 1},
        {"f_dc_1", 2},
        {"f_dc_2", 3}};
    for (uint32_t i = 0; i < 3 * ((degree + 1) * (degree + 1) - 1); ++i)
      f.emplace_back("f_rest_" + std::to_string(i), float(i + 10));
    return f;
  }
  void Write(const std::vector<std::pair<std::string, float>> &fields,
             bool binary = false, const std::string &extra = "") {
    std::ofstream out(path, std::ios::binary);
    out << "ply\nformat " << (binary ? "binary_little_endian" : "ascii")
        << " 1.0\nelement vertex 1\n";
    for (const auto &[name, value] : fields)
      out << "property float " << name << '\n';
    out << extra << "end_header\n";
    for (const auto &[name, value] : fields) {
      if (binary) {
        auto bits = std::bit_cast<uint32_t>(value);
        for (int b = 0; b < 4; ++b)
          out.put(char(bits >> (b * 8)));
      } else
        out << value << ' ';
    }
  }
};

TEST_F(GaussianTests, DecodesAllDegreesAndShuffledPropertiesInBothEncodings) {
  for (uint32_t degree = 0; degree <= 3; ++degree)
    for (bool binary : {false, true}) {
      auto fields = Fields(degree);
      std::reverse(fields.begin(), fields.end());
      Write(fields, binary);
      auto r = LoadGaussianPly(path);
      ASSERT_TRUE(r) << r.error;
      ASSERT_EQ(r.data.geometry.size(), 1u);
      EXPECT_EQ(r.data.sh_degree, degree);
      EXPECT_FLOAT_EQ(r.data.geometry[0].center_opacity.w, 0.5f);
      EXPECT_NEAR(r.data.geometry[0].covariance0.w, 4, 1e-5);
      EXPECT_FLOAT_EQ(r.data.sh[0], 1);
      EXPECT_FLOAT_EQ(r.data.sh[1], 2);
      if (degree) {
        uint32_t n = (degree + 1) * (degree + 1) - 1;
        EXPECT_FLOAT_EQ(r.data.sh[3], 10);
        EXPECT_FLOAT_EQ(r.data.sh[4], 10 + float(n));
        EXPECT_FLOAT_EQ(r.data.sh[5], 10 + float(2 * n));
      }
    }
}
TEST_F(GaussianTests, AppliesBasisToCovarianceAndPreservesShBasis) {
  Write(Fields(), true);
  GaussianImportSettings s;
  s.source_to_engine_basis = Mat3(0);
  s.source_to_engine_basis[0][1] = 1;
  s.source_to_engine_basis[1][0] = 1;
  s.source_to_engine_basis[2][2] = 1;
  s.unit_scale = 2;
  s.translation = Vec3(3, 0, 0);
  auto r = LoadGaussianPly(path, s);
  ASSERT_TRUE(r) << r.error;
  EXPECT_FLOAT_EQ(r.data.geometry[0].center_opacity.x, 7);
  EXPECT_NEAR(r.data.geometry[0].covariance0.x, 16, 1e-5);
  EXPECT_NEAR(r.data.geometry[0].covariance0.w, 4, 1e-5);
  EXPECT_EQ(r.data.source_to_engine_basis, s.source_to_engine_basis);
  EXPECT_NE(GaussianImportKey(s), GaussianImportKey({}));
}
TEST_F(GaussianTests, RejectsMalformedAndOverBudgetInputWithoutPartialData) {
  auto f = Fields();
  f.push_back(f.front());
  Write(f);
  EXPECT_FALSE(LoadGaussianPly(path));
  f = Fields();
  f.erase(f.begin());
  Write(f);
  EXPECT_FALSE(LoadGaussianPly(path));
  f = Fields(1);
  f.back().first = "f_rest_99";
  Write(f);
  EXPECT_FALSE(LoadGaussianPly(path));
  f = Fields();
  f[6].second = 0;
  Write(f);
  EXPECT_FALSE(LoadGaussianPly(path));
  f = Fields();
  f[3].second = 1000;
  Write(f);
  EXPECT_FALSE(LoadGaussianPly(path));
  f = Fields();
  f[0].second = std::numeric_limits<float>::quiet_NaN();
  Write(f, true);
  auto r = LoadGaussianPly(path);
  EXPECT_FALSE(r);
  EXPECT_TRUE(r.data.geometry.empty());
  EXPECT_NE(r.error.find("vertex 0 x"), std::string::npos);
  Write(Fields(), true);
  std::filesystem::resize_file(path, std::filesystem::file_size(path) - 1);
  EXPECT_FALSE(LoadGaussianPly(path));
  Write(Fields(), false, "element face 0\n");
  EXPECT_FALSE(LoadGaussianPly(path));
  Write(Fields(), false, "property list uchar int indices\n");
  EXPECT_FALSE(LoadGaussianPly(path));
  Write(Fields());
  GaussianImportSettings s;
  s.max_decoded_bytes = 1;
  EXPECT_FALSE(LoadGaussianPly(path, s));
  s = {};
  s.max_gaussians = 0;
  EXPECT_FALSE(LoadGaussianPly(path, s));
  s = {};
  s.source_to_engine_basis[0][0] = 2;
  EXPECT_FALSE(LoadGaussianPly(path, s));
}
TEST_F(GaussianTests, StableSigmoidForExtremeLogits) {
  for (float logit : {-1000.0f, 1000.0f}) {
    auto f = Fields();
    f[10].second = logit;
    Write(f);
    auto r = LoadGaussianPly(path);
    ASSERT_TRUE(r) << r.error;
    EXPECT_FLOAT_EQ(r.data.geometry[0].center_opacity.w, logit < 0 ? 0 : 1);
  }
}
TEST(GaussianSceneTests, ExtractsVisibilityLayerAndImmutableTransform) {
  Scene scene;
  auto *node = scene.CreateNodeForSetup("gaussian");
  auto handle = GaussianHandle::FromParts(1, 3);
  auto *component = node->AddComponent<GaussianSplatComponent>(handle);
  node->SetLayer(4);
  node->GetTransform().SetPosition(Vec3(1, 2, 3));
  scene.Update(0);
  RenderFrameData frame;
  scene.BuildRenderFrameData(&frame);
  ASSERT_EQ(frame.gaussians.size(), 1u);
  EXPECT_EQ(frame.gaussians[0].asset, handle);
  EXPECT_EQ(frame.gaussians[0].layer_mask, LayerBit(4));
  EXPECT_EQ(frame.gaussians[0].model[3], Vec4(1, 2, 3, 1));
  node->SetVisible(false);
  scene.BuildRenderFrameData(&frame);
  EXPECT_TRUE(frame.gaussians.empty());
  node->SetVisible(true);
  component->SetEnabled(false);
  scene.BuildRenderFrameData(&frame);
  EXPECT_TRUE(frame.gaussians.empty());
}
} // namespace
} // namespace leisure
