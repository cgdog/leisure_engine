#include "gaussian_viewer.h"

#include <utility>

using namespace leisure;

int main(int argc, char **argv) {
  GaussianAssetData data;
  data.geometry = {{Vec4(-0.4f, 0, -3, 0.9f), Vec4(0.09f, 0.04f, 0, 0.04f),
                    Vec4(0, 0.01f, 0, 0)},
                   {Vec4(0.3f, 0, -3.2f, 0.9f), Vec4(0.04f, -0.01f, 0, 0.1f),
                    Vec4(0, 0.01f, 0, 0)}};
  constexpr float sh = 0.2820947918f;
  data.sh = {(1 - 0.5f) / sh, -0.5f / sh, -0.5f / sh,      0,
             -0.5f / sh,      -0.5f / sh, (1 - 0.5f) / sh, 0};
  return examples::RunGaussianViewer(argc, argv, "Synthetic overlap",
                                     std::move(data));
}
