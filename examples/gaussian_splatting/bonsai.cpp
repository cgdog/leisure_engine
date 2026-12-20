#include "gaussian_viewer.h"

using namespace leisure;

int main(int argc, char **argv) {
  GaussianImportSettings settings;
  // Pinned Bonsai alignment: camera coordinates become Leisure's +Y/-Z.
  // R is source world-to-camera, with rows supplied by
  // alignment.runtime.json.
  Mat3 r;
  r[0] = Vec3(0.456920534f, -0.239306228f, 0.856712411f);
  r[1] = Vec3(0.639268406f, 0.758052078f, -0.129201207f);
  r[2] = Vec3(-0.618513970f, 0.606703862f, 0.499350471f);
  Mat3 flip(1);
  flip[1][1] = -1;
  flip[2][2] = -1;
  settings.source_to_engine_basis = flip * r;
  settings.unit_scale = 4.449707251f;
  settings.translation =
      flip * (r * Vec3(0.069458107f, 0.066803196f, 0.054623551f) +
              Vec3(0.250633473f, -2.215300334f, 3.591139529f));
  return examples::RunGaussianViewer(
      argc, argv, "Mip-NeRF 360 / Bonsai",
      examples::GaussianPly{"game://gaussian_splatting/bonsai.ply", settings});
}
