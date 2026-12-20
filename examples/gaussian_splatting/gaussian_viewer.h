#pragma once

#include <leisure/core/gaussian_asset.h>

#include <string>
#include <variant>

namespace leisure::examples {

struct GaussianPly {
  std::string path;
  GaussianImportSettings settings;
};

using GaussianSource = std::variant<GaussianAssetData, GaussianPly>;

// Each example supplies its scene. The viewer shares camera controls, rendering
// and capture options across both examples and all graphics backends.
int RunGaussianViewer(int argc, char **argv, std::string title,
                      GaussianSource source);

} // namespace leisure::examples
