#include "tooling/screenshot_writer.h"
#include "core/utf8_path.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

namespace leisure::tooling {

bool ResolveCapturePath(std::string_view path, std::filesystem::path &resolved) {
  if (path.empty() || path.find('\0') != std::string_view::npos)
    return false;
#ifdef _WIN32
  if (path.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
      !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(),
                           static_cast<int>(path.size()), nullptr, 0))
    return false;
#endif
  std::error_code error;
  resolved = std::filesystem::absolute(PathFromUtf8(path), error).lexically_normal();
  return !error && resolved.has_filename();
}

bool SameCapturePath(const std::filesystem::path &a, const std::filesystem::path &b) {
#ifdef _WIN32
  return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
  return a == b;
#endif
}

#ifdef _WIN32
namespace {
using WriteTask = std::packaged_task<ScreenshotWriteResult()>;
void CALLBACK RunScreenshotWork(PTP_CALLBACK_INSTANCE, void *context) {
  std::unique_ptr<WriteTask> owned(static_cast<WriteTask *>(context));
  (*owned)();
}
} // namespace

std::future<ScreenshotWriteResult> SubmitScreenshotWork(WriteTask task) {
  auto result = task.get_future();
  auto work = std::make_unique<WriteTask>(std::move(task));
  // The callback may run even before TrySubmitThreadpoolCallback returns.
  auto *context = work.release();
  if (!TrySubmitThreadpoolCallback(RunScreenshotWork, context, nullptr)) {
    work.reset(context);
    return {};
  }
  return result;
}
#endif

namespace {

void SetError(std::string* error_message, std::string message) {
  if (error_message) {
    *error_message = std::move(message);
  }
}

std::string PathUtf8(const std::filesystem::path& path) {
  const auto encoded = path.u8string();
  return {encoded.begin(), encoded.end()};
}

void WriteImageBytes(void* context, void* bytes, int size) {
  auto& output = *static_cast<std::ofstream*>(context);
  output.write(static_cast<const char*>(bytes), size);
}

void WriteLE16(std::ofstream& output, uint16_t value) {
  const char bytes[2] = {
      static_cast<char>(value & 0xff),
      static_cast<char>((value >> 8) & 0xff),
  };
  output.write(bytes, sizeof(bytes));
}

void WriteLE32(std::ofstream& output, uint32_t value) {
  const char bytes[4] = {
      static_cast<char>(value & 0xff),
      static_cast<char>((value >> 8) & 0xff),
      static_cast<char>((value >> 16) & 0xff),
      static_cast<char>((value >> 24) & 0xff),
  };
  output.write(bytes, sizeof(bytes));
}

std::string LowercaseExtension(const std::filesystem::path& path) {
  std::string extension = PathUtf8(path.extension());
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char character) {
                   return static_cast<char>(std::tolower(character));
                 });
  return extension;
}

bool ValidateImage(uint32_t width, uint32_t height,
                   std::span<const uint8_t> rgba8,
                   std::string* error_message) {
  if (width == 0 || height == 0) {
    SetError(error_message, "Screenshot dimensions must be non-zero");
    return false;
  }
  constexpr size_t kBytesPerPixel = 4;
  if (width > std::numeric_limits<size_t>::max() / kBytesPerPixel ||
      height > std::numeric_limits<size_t>::max() /
                   (static_cast<size_t>(width) * kBytesPerPixel)) {
    SetError(error_message, "Screenshot dimensions overflow the image size");
    return false;
  }
  const size_t expected_size =
      static_cast<size_t>(width) * height * kBytesPerPixel;
  if (rgba8.size() != expected_size) {
    SetError(error_message,
             "Screenshot pixel data does not match its dimensions");
    return false;
  }
  return true;
}

bool PrepareOutputDirectory(const std::filesystem::path& output_path,
                            std::string* error_message) {
  if (output_path.empty()) {
    SetError(error_message, "Screenshot output path is empty");
    return false;
  }
  if (!output_path.has_parent_path()) {
    return true;
  }
  std::error_code error;
  std::filesystem::create_directories(output_path.parent_path(), error);
  if (!error) {
    return true;
  }
  SetError(error_message,
           "Failed to create screenshot directory '" +
               PathUtf8(output_path.parent_path()) + "': " + error.message());
  return false;
}

bool WriteBMP(const std::filesystem::path& output_path, uint32_t width,
              uint32_t height, std::span<const uint8_t> rgba8,
              std::string* error_message) {
  constexpr uint32_t kFileHeaderBytes = 14;
  constexpr uint32_t kDibHeaderBytes = 40;
  constexpr uint32_t kBytesPerPixel = 4;
  const uint64_t row_bytes_64 = static_cast<uint64_t>(width) * kBytesPerPixel;
  const uint64_t image_bytes_64 = row_bytes_64 * height;
  const uint64_t pixel_offset_64 = kFileHeaderBytes + kDibHeaderBytes;
  const uint64_t file_bytes_64 = pixel_offset_64 + image_bytes_64;
  if (file_bytes_64 > std::numeric_limits<uint32_t>::max()) {
    SetError(error_message, "BMP screenshot exceeds the 32-bit file limit");
    return false;
  }

  std::ofstream output(output_path, std::ios::binary);
  if (!output) {
    SetError(error_message,
             "Failed to open screenshot file '" + PathUtf8(output_path) +
                 "'");
    return false;
  }

  const uint32_t row_bytes = static_cast<uint32_t>(row_bytes_64);
  const uint32_t image_bytes = static_cast<uint32_t>(image_bytes_64);
  const uint32_t pixel_offset = static_cast<uint32_t>(pixel_offset_64);
  const uint32_t file_bytes = static_cast<uint32_t>(file_bytes_64);
  output.put('B');
  output.put('M');
  WriteLE32(output, file_bytes);
  WriteLE16(output, 0);
  WriteLE16(output, 0);
  WriteLE32(output, pixel_offset);

  WriteLE32(output, kDibHeaderBytes);
  WriteLE32(output, width);
  WriteLE32(output, height);
  WriteLE16(output, 1);
  WriteLE16(output, 32);
  WriteLE32(output, 0);
  WriteLE32(output, image_bytes);
  WriteLE32(output, 2835);
  WriteLE32(output, 2835);
  WriteLE32(output, 0);
  WriteLE32(output, 0);

  std::vector<uint8_t> row(row_bytes);
  for (uint32_t y = 0; y < height; ++y) {
    const uint32_t source_y = height - 1u - y;
    const size_t source_offset = static_cast<size_t>(source_y) * row_bytes;
    for (uint32_t x = 0; x < width; ++x) {
      const size_t source = source_offset + static_cast<size_t>(x) * 4;
      const size_t destination = static_cast<size_t>(x) * 4;
      row[destination + 0] = rgba8[source + 2];
      row[destination + 1] = rgba8[source + 1];
      row[destination + 2] = rgba8[source + 0];
      row[destination + 3] = 255;
    }
    output.write(reinterpret_cast<const char*>(row.data()), row.size());
  }
  output.close();
  if (output.good()) {
    return true;
  }
  SetError(error_message,
           "Failed while writing BMP screenshot '" + PathUtf8(output_path) +
               "'");
  return false;
}

}  // namespace

bool WriteScreenshot(const std::filesystem::path& output_path,
                     uint32_t width, uint32_t height,
                     std::span<const uint8_t> rgba8,
                     std::string* error_message) {
  if (error_message) {
    error_message->clear();
  }
  if (!ValidateImage(width, height, rgba8, error_message) ||
      !PrepareOutputDirectory(output_path, error_message)) {
    return false;
  }

  if (width > static_cast<uint32_t>(std::numeric_limits<int>::max() / 4) ||
      height > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
    SetError(error_message,
             "Screenshot dimensions exceed the image codec limit");
    return false;
  }
  const std::string extension = LowercaseExtension(output_path);
  const int image_width = static_cast<int>(width);
  const int image_height = static_cast<int>(height);
  if (extension == ".bmp") {
    return WriteBMP(output_path, width, height, rgba8, error_message);
  }
  if (extension != ".png" && extension != ".jpg" && extension != ".jpeg") {
    SetError(error_message,
             "Unsupported screenshot extension '" + extension +
                 "'; use .png, .jpg, .jpeg, or .bmp");
    return false;
  }
  // std::ofstream's filesystem::path overload opens the native UTF-16 path
  // on Windows. The codec callback writes bytes only, avoiding its narrow
  // fopen path and the process ANSI codepage on all encoded image formats.
  std::ofstream output(output_path, std::ios::binary);
  if (!output) {
    SetError(error_message, "Failed to open screenshot file '" + PathUtf8(output_path) + "'");
    return false;
  }
  const int write_result = extension == ".png"
      ? stbi_write_png_to_func(WriteImageBytes, &output, image_width,
                              image_height, 4, rgba8.data(), image_width * 4)
      : stbi_write_jpg_to_func(WriteImageBytes, &output, image_width,
                              image_height, 4, rgba8.data(), 95);
  output.flush();
  if (write_result != 0 && output.good()) {
    return true;
  }
  SetError(error_message,
           "Image codec failed to write screenshot '" +
               PathUtf8(output_path) + "'");
  return false;
}

bool WriteScreenshotAtomically(const std::filesystem::path &path, uint32_t width, uint32_t height,
                               std::span<const uint8_t> rgba8, std::string *error_message) {
  if (!PrepareOutputDirectory(path, error_message))
    return false;
  // Reserve a private sibling directory atomically. A real photograph named
  // fish.partial.bmp must never be truncated while publishing fish.bmp.
  static std::atomic<uint64_t> next_id{0};
  std::filesystem::path scratch;
  std::error_code error;
  for (unsigned attempt = 0; attempt != 64; ++attempt) {
    auto candidate = path.parent_path() /
        (".leisure-capture-" + std::to_string(next_id.fetch_add(1, std::memory_order_relaxed)));
    if (std::filesystem::create_directory(candidate, error)) {
      scratch = std::move(candidate);
      break;
    }
    if (error && error != std::errc::file_exists)
      break;
  }
  if (scratch.empty()) {
    SetError(error_message, error ? error.message() : "No free screenshot staging directory");
    return false;
  }
  auto staged = scratch / "frame";
  staged += path.extension();
  const bool encoded = WriteScreenshot(staged, width, height, rgba8, error_message);
  if (encoded)
    std::filesystem::rename(staged, path, error);
  const bool saved = encoded && !error;
  if (error && error_message)
    *error_message = error.message();
  if (!saved)
    std::filesystem::remove(staged, error);
  std::filesystem::remove(scratch, error);
  return saved;
}

}  // namespace leisure::tooling
