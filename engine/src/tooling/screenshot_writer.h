#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace leisure::tooling {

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

/** Publish a complete image by same-directory rename. */
bool WriteScreenshotAtomically(const std::filesystem::path &output_path, uint32_t width,
                               uint32_t height, std::span<const uint8_t> rgba8,
                               std::string *error_message = nullptr);

}  // namespace leisure::tooling
