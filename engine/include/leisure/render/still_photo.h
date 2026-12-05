#pragma once

#include "leisure/render/frame_data.h"
#include <array>
#include <cmath>
#include <cstdint>

namespace leisure {
/** A single saved exposure. Pupil radius is image-space radius at infinity, in pixels. */
struct StillPhotoSettings {
  float focus_distance = 1.0f;
  float pupil_radius_pixels = 1.0f;
  uint32_t sample_count = 5;
  bool IsValid() const {
    return std::isfinite(focus_distance) && focus_distance > 0.0f &&
           std::isfinite(pupil_radius_pixels) && pupil_radius_pixels >= 0.0f &&
           pupil_radius_pixels <= 32.0f && (sample_count == 3 || sample_count == 5);
  }
};

/** Preserve the projection of the focal plane for all samples of a thin lens.
 * The caller supplies a validated perspective camera, nonzero dimensions and index < sample_count. */
inline FrameParams StillPhotoView(FrameParams eye, Vec2 dimensions, uint32_t index,
                                  const StillPhotoSettings &lens) {
  constexpr std::array<Vec2, 5> five = {Vec2(0), Vec2(.70710678f, .70710678f),
                                        Vec2(-.70710678f, .70710678f), Vec2(-.70710678f, -.70710678f),
                                        Vec2(.70710678f, -.70710678f)};
  constexpr std::array<Vec2, 3> three = {Vec2(0, .81649658f), Vec2(-.70710678f, -.40824829f),
                                         Vec2(.70710678f, -.40824829f)};
  const auto coord = lens.sample_count == 3 ? three[index] : five[index];
  const float focus = lens.focus_distance;
  const auto offset = 2.f * lens.pupil_radius_pixels * focus * coord /
                      (dimensions * Vec2(eye.projection[0][0], eye.projection[1][1]));
  eye.view[3][0] -= offset.x;
  eye.view[3][1] -= offset.y;
  eye.projection[2][0] -= eye.projection[0][0] * offset.x / focus;
  eye.projection[2][1] -= eye.projection[1][1] * offset.y / focus;
  eye.view_proj = eye.projection * eye.view;
  eye.camera_pos = Vec3(Inverse(eye.view)[3]);
  return eye;
}
} // namespace leisure
