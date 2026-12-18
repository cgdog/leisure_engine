#pragma once

#include <cstdint>
#include <filesystem>
#include <future>
#include <span>
#include <string>
#include <string_view>

namespace leisure::tooling {

// Resolve the destination once, before handing the pixels to another thread.
bool ResolveCapturePath(std::string_view path, std::filesystem::path &resolved);
bool SameCapturePath(const std::filesystem::path &a, const std::filesystem::path &b);

struct ScreenshotWriteResult {
  bool saved = false;
  double encode_and_write_ms = 0;
  std::string error;
};

#ifdef _WIN32
// A rejected Windows worker submission yields an invalid future. This is
// a recoverable ticket failure in builds without C++ exception handling.
std::future<ScreenshotWriteResult>
SubmitScreenshotWork(std::packaged_task<ScreenshotWriteResult()> task);
#endif

/**
 * Writes a tightly packed, top-left-origin RGBA8 image as PNG, JPEG, or BMP.
 *
 * This is an internal tooling helper. Runtime frame capture remains owned by
 * Engine and the swapchain; image encoding and filesystem output live here so
 * the lifecycle implementation does not depend on codec details.
 */
bool WriteScreenshot(const std::filesystem::path& output_path,
                     uint32_t width, uint32_t height,
                     std::span<const uint8_t> rgba8,
                     std::string* error_message = nullptr);

/** Publish a complete image by rename from a private directory on the same volume. */
bool WriteScreenshotAtomically(const std::filesystem::path &output_path, uint32_t width,
                               uint32_t height, std::span<const uint8_t> rgba8,
                               std::string *error_message = nullptr);

}  // namespace leisure::tooling
