#pragma once

#include <cstdint>

namespace leisure {
class IRHISwapchain;
class IRHITexture;
struct RHISwapchainCapture;

/** Exactly one source. A displayed image must be in Present and an
 * offscreen RGBA8 target in CopySource with TransferSrc usage. */
struct RHIImageReadbackSource {
  IRHISwapchain *swapchain = nullptr;
  uint32_t image_index = 0;
  IRHITexture *texture = nullptr;
};

/** Owned staging memory. The caller keeps this alive through submission
 * and calls Read only after the submitting fence completes. Reads return
 * tightly packed, top-left RGBA8 without gamma conversion. */
class IRHIImageReadback {
public:
  virtual ~IRHIImageReadback() = default;
  virtual bool Read(RHISwapchainCapture &out) = 0;
};
} // namespace leisure
