#pragma once
#include "leisure/math/math.h"
#include "leisure/render/handles.h"
#include "leisure/scene/component.h"

namespace leisure {
/** A shared static Gaussian asset. Node transform/visibility/layers apply
 * during extraction. Does not own GPU storage, participate in lighting, or
 * supply collision geometry. */
class GaussianSplatComponent final : public Component {
public:
  /** Creates a non-owning reference to a renderer asset. */
  explicit GaussianSplatComponent(GaussianHandle asset = {}) : asset_(asset) {}
  ComponentTypeId GetComponentTypeId() const noexcept override {
    return leisure::GetComponentTypeId<GaussianSplatComponent>();
  }
  /** Replaces/queries the asset used by subsequent frame snapshots. */
  void SetAsset(GaussianHandle asset) { asset_ = asset; }
  GaussianHandle GetAsset() const { return asset_; }
  /** Sets/queries RGB tint in the active blend color space, plus opacity multiplier. */
  void SetTint(Vec4 tint) { tint_ = tint; }
  Vec4 GetTint() const { return tint_; }

private:
  GaussianHandle asset_;
  Vec4 tint_ = Vec4(1);
};
} // namespace leisure
