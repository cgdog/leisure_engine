#include <leisure/rhi/rhi_command_buffer.h>
#include <leisure/rhi/rhi_swapchain.h>
#include <leisure/rhi/rhi_constants.h>
#include <leisure/rhi/rhi_factory.h>

#include "../src/render/shader_artifact.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/spdlog.h>

namespace leisure {
namespace {

struct ConformanceArtifact {
  std::string label;
  std::string path;
};

struct ConformanceTestRecord {
  std::string suite;
  std::string name;
  std::string backend;
  std::string status;
  int elapsed_ms = 0;
  std::vector<std::string> messages;
  std::vector<ConformanceArtifact> artifacts;
  size_t backend_log_message_count = 0;
};

struct ConformanceVertex {
  float position[3] = {};
  float color[3] = {};
};

std::filesystem::path g_artifact_dir;
std::map<std::string, std::vector<ConformanceArtifact>> g_test_artifacts;
std::mutex g_backend_logs_mutex;
std::map<std::string, std::vector<std::string>> g_test_backend_logs;

std::string TestKey(std::string_view suite, std::string_view name) {
  std::string key(suite);
  key.push_back('.');
  key.append(name);
  return key;
}

std::string CurrentTestKey() {
  const ::testing::TestInfo *test_info =
      ::testing::UnitTest::GetInstance()->current_test_info();
  if (!test_info) {
    return {};
  }
  return TestKey(test_info->test_suite_name(), test_info->name());
}

std::string SanitizeArtifactName(std::string_view value) {
  std::string sanitized;
  sanitized.reserve(value.size());
  for (char ch : value) {
    const auto byte = static_cast<unsigned char>(ch);
    if (std::isalnum(byte) || ch == '-' || ch == '_' || ch == '.') {
      sanitized.push_back(ch);
    } else {
      sanitized.push_back('_');
    }
  }
  return sanitized;
}

std::filesystem::path CurrentTestArtifactPath(std::string_view suffix) {
  if (g_artifact_dir.empty()) {
    return {};
  }
  const ::testing::TestInfo *test_info =
      ::testing::UnitTest::GetInstance()->current_test_info();
  if (!test_info) {
    return {};
  }
  const std::string stem = SanitizeArtifactName(
      TestKey(test_info->test_suite_name(), test_info->name()));
  return g_artifact_dir / (stem + "." + std::string(suffix));
}

void RegisterCurrentTestArtifact(std::string_view label,
                                 const std::filesystem::path &path) {
  if (path.empty()) {
    return;
  }
  const std::string key = CurrentTestKey();
  if (key.empty()) {
    return;
  }
  g_test_artifacts[key].push_back(
      ConformanceArtifact{std::string(label), path.string()});
}

std::vector<ConformanceArtifact>
ConsumeArtifactsForTest(std::string_view suite, std::string_view name) {
  const std::string key = TestKey(suite, name);
  auto iter = g_test_artifacts.find(key);
  if (iter == g_test_artifacts.end()) {
    return {};
  }
  std::vector<ConformanceArtifact> artifacts = std::move(iter->second);
  g_test_artifacts.erase(iter);
  return artifacts;
}

void StoreBackendLogLine(std::string line) {
  const std::string key = CurrentTestKey();
  if (key.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_backend_logs_mutex);
  g_test_backend_logs[key].push_back(std::move(line));
}

std::vector<std::string> ConsumeBackendLogsForTest(std::string_view suite,
                                                   std::string_view name) {
  const std::string key = TestKey(suite, name);
  std::lock_guard<std::mutex> lock(g_backend_logs_mutex);
  auto iter = g_test_backend_logs.find(key);
  if (iter == g_test_backend_logs.end()) {
    return {};
  }
  std::vector<std::string> logs = std::move(iter->second);
  g_test_backend_logs.erase(iter);
  return logs;
}

std::string BackendNameFromTestName(std::string_view test_name) {
  const size_t slash = test_name.rfind('/');
  if (slash == std::string_view::npos || slash + 1 >= test_name.size()) {
    return {};
  }
  return std::string(test_name.substr(slash + 1));
}

std::filesystem::path ConformanceShaderPath(const char *shader_name) {
#ifdef __EMSCRIPTEN__
  return std::filesystem::path("/tests/shaders/conformance") / shader_name;
#else
  return std::filesystem::path(__FILE__).parent_path() / "assets" / "shaders" /
         "conformance" / shader_name;
#endif
}

RHIShaderArtifact ConformanceShaderArtifact(const char *shader_name,
                                            RHIShaderStage stage,
                                            RHIBackend backend) {
  RHIShaderArtifact artifact;
  artifact.stage = stage;
  artifact.target = RHIShaderTargetForBackend(backend);
  artifact.source_path = ConformanceShaderPath(shader_name).string();
  EXPECT_TRUE(render_detail::LoadShaderArtifactPayload(artifact, false))
      << artifact.source_path;
  return artifact;
}

std::string EscapeJson(std::string_view value) {
  std::ostringstream out;
  for (char ch : value) {
    const auto byte = static_cast<unsigned char>(ch);
    switch (ch) {
    case '\\':
      out << "\\\\";
      break;
    case '"':
      out << "\\\"";
      break;
    case '\b':
      out << "\\b";
      break;
    case '\f':
      out << "\\f";
      break;
    case '\n':
      out << "\\n";
      break;
    case '\r':
      out << "\\r";
      break;
    case '\t':
      out << "\\t";
      break;
    default:
      if (byte < 0x20) {
        out << "\\u00";
        constexpr char digits[] = "0123456789abcdef";
        out << digits[(byte >> 4) & 0xf] << digits[byte & 0xf];
      } else {
        out << ch;
      }
      break;
    }
  }
  return out.str();
}

void WriteLE16(std::ofstream &output, uint16_t value) {
  output.put(static_cast<char>(value & 0xffu));
  output.put(static_cast<char>((value >> 8u) & 0xffu));
}

void WriteLE32(std::ofstream &output, uint32_t value) {
  output.put(static_cast<char>(value & 0xffu));
  output.put(static_cast<char>((value >> 8u) & 0xffu));
  output.put(static_cast<char>((value >> 16u) & 0xffu));
  output.put(static_cast<char>((value >> 24u) & 0xffu));
}

bool WriteRGBA8AsBMP(const std::filesystem::path &path, uint32_t width,
                     uint32_t height, const std::vector<uint8_t> &rgba) {
  if (path.empty() || width == 0 || height == 0) {
    return false;
  }
  const size_t expected_size =
      static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
  if (rgba.size() != expected_size) {
    return false;
  }

  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  if (error) {
    return false;
  }

  std::ofstream output(path, std::ios::binary);
  if (!output) {
    return false;
  }

  constexpr uint32_t file_header_size = 14;
  constexpr uint32_t info_header_size = 40;
  const uint32_t row_bytes = width * 4u;
  const uint32_t pixel_data_size = row_bytes * height;
  const uint32_t pixel_data_offset = file_header_size + info_header_size;
  const uint32_t file_size = pixel_data_offset + pixel_data_size;

  output.put('B');
  output.put('M');
  WriteLE32(output, file_size);
  WriteLE16(output, 0);
  WriteLE16(output, 0);
  WriteLE32(output, pixel_data_offset);

  WriteLE32(output, info_header_size);
  WriteLE32(output, width);
  WriteLE32(output, height);
  WriteLE16(output, 1);
  WriteLE16(output, 32);
  WriteLE32(output, 0);
  WriteLE32(output, pixel_data_size);
  WriteLE32(output, 2835);
  WriteLE32(output, 2835);
  WriteLE32(output, 0);
  WriteLE32(output, 0);

  for (uint32_t y = 0; y < height; ++y) {
    const uint32_t source_y = height - 1u - y;
    const size_t source_row =
        static_cast<size_t>(source_y) * static_cast<size_t>(width) * 4u;
    for (uint32_t x = 0; x < width; ++x) {
      const size_t offset = source_row + static_cast<size_t>(x) * 4u;
      output.put(static_cast<char>(rgba[offset + 2]));
      output.put(static_cast<char>(rgba[offset + 1]));
      output.put(static_cast<char>(rgba[offset + 0]));
      output.put(static_cast<char>(rgba[offset + 3]));
    }
  }

  return output.good();
}

const std::array<RHIFormat, 29> &AllTextureFormats() {
  static constexpr std::array<RHIFormat, 29> kFormats = {
      RHIFormat::R8G8B8A8_UNORM,
      RHIFormat::R8G8B8A8_SRGB,
      RHIFormat::B8G8R8A8_UNORM,
      RHIFormat::B8G8R8A8_SRGB,
      RHIFormat::R8_UNORM,
      RHIFormat::R16G16B16A16_SFLOAT,
      RHIFormat::R16G16_SFLOAT,
      RHIFormat::R32G32B32A32_SFLOAT,
      RHIFormat::BC1_RGB_UNORM_BLOCK,
      RHIFormat::BC1_RGB_SRGB_BLOCK,
      RHIFormat::BC1_RGBA_UNORM_BLOCK,
      RHIFormat::BC1_RGBA_SRGB_BLOCK,
      RHIFormat::BC2_UNORM_BLOCK,
      RHIFormat::BC2_SRGB_BLOCK,
      RHIFormat::BC3_UNORM_BLOCK,
      RHIFormat::BC3_SRGB_BLOCK,
      RHIFormat::BC4_UNORM_BLOCK,
      RHIFormat::BC5_UNORM_BLOCK,
      RHIFormat::BC6H_UFLOAT_BLOCK,
      RHIFormat::BC6H_SFLOAT_BLOCK,
      RHIFormat::BC7_UNORM_BLOCK,
      RHIFormat::BC7_SRGB_BLOCK,
      RHIFormat::ETC2_R8G8B8_UNORM_BLOCK,
      RHIFormat::ETC2_R8G8B8_SRGB_BLOCK,
      RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK,
      RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK,
      RHIFormat::ASTC_4x4_UNORM_BLOCK,
      RHIFormat::ASTC_4x4_SRGB_BLOCK,
      RHIFormat::D32_SFLOAT,
  };
  return kFormats;
}

const char *JsonBool(bool value) { return value ? "true" : "false"; }

bool WriteBackendCapabilitiesArtifact(const IRHIDevice &device) {
  const std::filesystem::path path =
      CurrentTestArtifactPath("capabilities.json");
  if (path.empty()) {
    return true;
  }

  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  if (error) {
    return false;
  }

  std::ofstream out(path);
  if (!out) {
    return false;
  }

  const RHIBackendCapabilities capabilities = device.GetCapabilities();
  out << "{\n";
  out << "  \"schema\": \"leisure.rhi_capabilities.v3\",\n";
  out << "  \"backend\": \""
      << EscapeJson(GetRHIBackendName(device.GetBackend())) << "\",\n";
  out << "  \"device_name\": \"" << EscapeJson(device.GetDeviceName())
      << "\",\n";
  out << "  \"graphics_queue_available\": "
      << JsonBool(device.GetQueue(RHIQueueType::Graphics) != nullptr)
      << ",\n";
  out << "  \"capabilities\": {\n";
  out << "    \"supports_compute\": " << JsonBool(capabilities.supports_compute)
      << ",\n";
  out << "    \"supports_buffer_readback\": "
      << JsonBool(capabilities.supports_buffer_readback) << ",\n";
  out << "    \"supports_texture_readback\": "
      << JsonBool(capabilities.supports_texture_readback) << ",\n";
  out << "    \"supports_depth_sampling\": "
      << JsonBool(capabilities.supports_depth_sampling) << ",\n";
  out << "    \"supports_mrt\": " << JsonBool(capabilities.supports_mrt)
      << ",\n";
  out << "    \"supports_timestamp_queries\": "
      << JsonBool(capabilities.supports_timestamp_queries) << ",\n";
  out << "    \"supports_secondary_command_buffers\": "
      << JsonBool(capabilities.supports_secondary_command_buffers) << ",\n";
  out << "    \"supports_descriptor_indexing\": "
      << JsonBool(capabilities.supports_descriptor_indexing) << ",\n";
  out << "    \"supports_bindless_resources\": "
      << JsonBool(capabilities.supports_bindless_resources) << ",\n";
  out << "    \"supports_swapchain_capture\": "
      << JsonBool(capabilities.supports_swapchain_capture) << ",\n";
  out << "    \"supports_compressed_texture_family_bc\": "
      << JsonBool(capabilities.supports_compressed_texture_family_bc) << ",\n";
  out << "    \"supports_compressed_texture_family_etc2\": "
      << JsonBool(capabilities.supports_compressed_texture_family_etc2)
      << ",\n";
  out << "    \"supports_compressed_texture_family_astc\": "
      << JsonBool(capabilities.supports_compressed_texture_family_astc)
      << ",\n";
  out << "    \"max_color_attachments\": " << capabilities.max_color_attachments
      << ",\n";
  out << "    \"max_texture_dimension_2d\": "
      << capabilities.max_texture_dimension_2d << ",\n";
  out << "    \"max_storage_buffer_range\": "
      << capabilities.max_storage_buffer_range << ",\n";
  out << "    \"min_storage_buffer_offset_alignment\": "
      << capabilities.min_storage_buffer_offset_alignment << "\n";
  out << "  },\n";
  out << "  \"texture_formats\": [\n";
  const auto &formats = AllTextureFormats();
  for (size_t i = 0; i < formats.size(); ++i) {
    const RHIFormat format = formats[i];
    const RHITextureFormatFeatureFlags features =
        device.GetTextureFormatFeatures(format);
    out << "    {\n";
    out << "      \"format\": \"" << RHIFormatName(format) << "\",\n";
    out << "      \"supports_sampled\": "
        << JsonBool(device.SupportsTextureFormat(format)) << ",\n";
    out << "      \"feature_mask\": " << features << ",\n";
    out << "      \"features\": \""
        << EscapeJson(RHITextureFormatFeatureFlagsToString(features)) << "\"\n";
    out << "    }" << (i + 1 < formats.size() ? "," : "") << "\n";
  }
  out << "  ]\n";
  out << "}\n";

  if (!out.good()) {
    return false;
  }
  RegisterCurrentTestArtifact("backend_capabilities", path);
  return true;
}

void WriteCurrentRenderTargetMismatchArtifacts(
    uint32_t width, uint32_t height, const std::vector<uint8_t> &actual,
    const std::vector<uint8_t> &expected, std::string_view label_prefix) {
  const std::string actual_suffix = std::string(label_prefix) + ".actual.bmp";
  const std::filesystem::path actual_path =
      CurrentTestArtifactPath(actual_suffix);
  if (WriteRGBA8AsBMP(actual_path, width, height, actual)) {
    RegisterCurrentTestArtifact(std::string(label_prefix) + "_actual_image",
                                actual_path);
  }

  const std::string expected_suffix =
      std::string(label_prefix) + ".expected.bmp";
  const std::filesystem::path expected_path =
      CurrentTestArtifactPath(expected_suffix);
  if (WriteRGBA8AsBMP(expected_path, width, height, expected)) {
    RegisterCurrentTestArtifact(std::string(label_prefix) + "_expected_image",
                                expected_path);
  }
}

class ConformanceLogSink final : public spdlog::sinks::base_sink<std::mutex> {
protected:
  void sink_it_(const spdlog::details::log_msg &msg) override {
    spdlog::memory_buf_t formatted;
    formatter_->format(msg, formatted);
    StoreBackendLogLine(std::string(formatted.data(), formatted.size()));
  }

  void flush_() override {}
};

std::shared_ptr<spdlog::sinks::sink> InstallConformanceLogSink() {
  auto logger = spdlog::default_logger();
  if (!logger) {
    return nullptr;
  }
  auto sink = std::make_shared<ConformanceLogSink>();
  sink->set_pattern("[%l] %v");
  sink->set_level(spdlog::level::trace);
  logger->sinks().push_back(sink);
  return sink;
}

void RemoveConformanceLogSink(
    const std::shared_ptr<spdlog::sinks::sink> &sink) {
  if (!sink) {
    return;
  }
  auto logger = spdlog::default_logger();
  if (!logger) {
    return;
  }
  auto &sinks = logger->sinks();
  sinks.erase(std::remove(sinks.begin(), sinks.end(), sink), sinks.end());
}

class ConformanceSummaryListener final
    : public ::testing::EmptyTestEventListener {
public:
  explicit ConformanceSummaryListener(std::filesystem::path artifact_dir)
      : artifact_dir_(std::move(artifact_dir)) {}

  void OnTestEnd(const ::testing::TestInfo &test_info) override {
    const ::testing::TestResult *result = test_info.result();
    ConformanceTestRecord record{};
    record.suite = test_info.test_suite_name();
    record.name = test_info.name();
    record.backend = BackendNameFromTestName(record.name);
    record.elapsed_ms = static_cast<int>(result->elapsed_time());
    if (result->Failed()) {
      record.status = "failed";
      ++failed_;
    } else if (result->Skipped()) {
      record.status = "skipped";
      ++skipped_;
    } else {
      record.status = "passed";
      ++passed_;
    }
    record.artifacts = ConsumeArtifactsForTest(record.suite, record.name);
    std::vector<std::string> backend_logs =
        ConsumeBackendLogsForTest(record.suite, record.name);
    record.backend_log_message_count = backend_logs.size();
    if (!backend_logs.empty() && !artifact_dir_.empty()) {
      WriteBackendLogArtifact(&record, backend_logs);
    }

    for (int index = 0; index < result->total_part_count(); ++index) {
      const ::testing::TestPartResult &part = result->GetTestPartResult(index);
      if (part.failed() || part.skipped()) {
        record.messages.emplace_back(part.message());
      }
    }
    if ((result->Failed() || result->Skipped()) && !artifact_dir_.empty()) {
      WriteLogArtifact(&record);
    }
    records_.push_back(std::move(record));
  }

  void OnTestProgramEnd(const ::testing::UnitTest &) override {
    if (artifact_dir_.empty()) {
      return;
    }
    std::error_code error;
    std::filesystem::create_directories(artifact_dir_, error);
    if (error) {
      std::cerr << "Failed to create RHI conformance artifact dir '"
                << artifact_dir_.string() << "': " << error.message() << "\n";
      return;
    }

    const std::filesystem::path summary_path = artifact_dir_ / "summary.json";
    std::ofstream out(summary_path);
    if (!out) {
      std::cerr << "Failed to write RHI conformance summary '"
                << summary_path.string() << "'\n";
      return;
    }

    out << "{\n";
    out << "  \"schema\": \"leisure.rhi_conformance.summary.v1\",\n";
    out << "  \"total\": " << records_.size() << ",\n";
    out << "  \"passed\": " << passed_ << ",\n";
    out << "  \"skipped\": " << skipped_ << ",\n";
    out << "  \"failed\": " << failed_ << ",\n";
    out << "  \"tests\": [\n";
    for (size_t i = 0; i < records_.size(); ++i) {
      const ConformanceTestRecord &record = records_[i];
      out << "    {\n";
      out << "      \"suite\": \"" << EscapeJson(record.suite) << "\",\n";
      out << "      \"name\": \"" << EscapeJson(record.name) << "\",\n";
      out << "      \"backend\": \"" << EscapeJson(record.backend) << "\",\n";
      out << "      \"status\": \"" << EscapeJson(record.status) << "\",\n";
      out << "      \"elapsed_ms\": " << record.elapsed_ms << ",\n";
      out << "      \"backend_log_messages\": "
          << record.backend_log_message_count << ",\n";
      out << "      \"messages\": [";
      for (size_t message_index = 0; message_index < record.messages.size();
           ++message_index) {
        if (message_index > 0) {
          out << ", ";
        }
        out << "\"" << EscapeJson(record.messages[message_index]) << "\"";
      }
      out << "],\n";
      out << "      \"artifacts\": [";
      for (size_t artifact_index = 0; artifact_index < record.artifacts.size();
           ++artifact_index) {
        const ConformanceArtifact &artifact = record.artifacts[artifact_index];
        if (artifact_index > 0) {
          out << ", ";
        }
        out << "{";
        out << "\"label\": \"" << EscapeJson(artifact.label) << "\", ";
        out << "\"path\": \"" << EscapeJson(artifact.path) << "\"";
        out << "}";
      }
      out << "]\n";
      out << "    }" << (i + 1 < records_.size() ? "," : "") << "\n";
    }
    out << "  ]\n";
    out << "}\n";
  }

private:
  void WriteBackendLogArtifact(ConformanceTestRecord *record,
                               const std::vector<std::string> &logs) const {
    if (!record || logs.empty()) {
      return;
    }
    std::error_code error;
    std::filesystem::create_directories(artifact_dir_, error);
    if (error) {
      return;
    }

    const std::filesystem::path log_path =
        artifact_dir_ /
        (SanitizeArtifactName(TestKey(record->suite, record->name)) +
         ".backend.log");
    std::ofstream log(log_path);
    if (!log) {
      return;
    }
    for (const std::string &line : logs) {
      log << line;
      if (line.empty() || line.back() != '\n') {
        log << '\n';
      }
    }
    if (log.good()) {
      record->artifacts.push_back(
          ConformanceArtifact{"backend_log", log_path.string()});
    }
  }

  void WriteLogArtifact(ConformanceTestRecord *record) const {
    if (!record) {
      return;
    }
    std::error_code error;
    std::filesystem::create_directories(artifact_dir_, error);
    if (error) {
      return;
    }

    const std::filesystem::path log_path =
        artifact_dir_ /
        (SanitizeArtifactName(TestKey(record->suite, record->name)) + ".log");
    std::ofstream log(log_path);
    if (!log) {
      return;
    }
    log << "suite: " << record->suite << "\n";
    log << "name: " << record->name << "\n";
    log << "backend: " << record->backend << "\n";
    log << "status: " << record->status << "\n";
    log << "elapsed_ms: " << record->elapsed_ms << "\n";
    if (!record->messages.empty()) {
      log << "messages:\n";
      for (const std::string &message : record->messages) {
        log << message << "\n";
      }
    }
    if (!record->artifacts.empty()) {
      log << "artifacts:\n";
      for (const ConformanceArtifact &artifact : record->artifacts) {
        log << artifact.label << ": " << artifact.path << "\n";
      }
    }
    if (log.good()) {
      record->artifacts.push_back(
          ConformanceArtifact{"case_log", log_path.string()});
    }
  }

  std::filesystem::path artifact_dir_;
  std::vector<ConformanceTestRecord> records_;
  size_t passed_ = 0;
  size_t skipped_ = 0;
  size_t failed_ = 0;
};

std::filesystem::path ExtractArtifactDir(int *argc, char **argv) {
  std::filesystem::path artifact_dir;
  int write_index = 1;
  for (int read_index = 1; read_index < *argc; ++read_index) {
    std::string_view arg(argv[read_index]);
    constexpr std::string_view prefix = "--artifact-dir=";
    if (arg == "--artifact-dir") {
      if (read_index + 1 < *argc) {
        artifact_dir = argv[++read_index];
      }
      continue;
    }
    if (arg.rfind(prefix, 0) == 0) {
      artifact_dir = std::string(arg.substr(prefix.size()));
      continue;
    }
    argv[write_index++] = argv[read_index];
  }
  *argc = write_index;
  argv[write_index] = nullptr;
  return artifact_dir;
}

std::string BackendTestName(const ::testing::TestParamInfo<RHIBackend> &info) {
  return GetRHIBackendName(info.param);
}

std::unique_ptr<IRHIDevice> CreateInitializedDevice(RHIBackend backend) {
  RHIDeviceConfig config{};
  config.backend = backend;
  config.application_name = "leisure_rhi_conformance_tests";
  config.enable_debug_validation =
      std::getenv("LEISURE_RHI_CONFORMANCE_DEBUG_VALIDATION") != nullptr;
  config.enable_presentation = false;
  if (backend == RHIBackend::D3D12) {
    const char *adapter = std::getenv("LEISURE_D3D12_ADAPTER");
    if (adapter &&
        (std::string_view(adapter) == "warp" ||
         std::string_view(adapter) == "software")) {
      config.adapter_preference = RHIAdapterPreference::Software;
    }
  }

  auto device = CreateRHIDevice(config);
  if (!device || !device->Initialize()) {
    if (backend == RHIBackend::WebGPU)
      ADD_FAILURE() << "WebGPU adapter or device initialization failed";
    return nullptr;
  }
  return device;
}

bool CurrentBackendLogContains(std::string_view needle) {
  const std::string key = CurrentTestKey();
  std::lock_guard<std::mutex> lock(g_backend_logs_mutex);
  const auto iter = g_test_backend_logs.find(key);
  if (iter == g_test_backend_logs.end()) {
    return false;
  }
  return std::any_of(iter->second.begin(), iter->second.end(),
                     [needle](const std::string &line) {
                       return line.find(needle) != std::string::npos;
                     });
}

bool SubmitAndWait(IRHIDevice *device, IRHICommandBuffer *command_buffer,
                   uint64_t timeout = UINT64_MAX) {
  if (!device || !command_buffer) {
    return false;
  }
  IRHICommandQueue *queue = device->GetQueue(RHIQueueType::Graphics);
  auto fence = device->CreateTimelineFence(0);
  return queue && fence &&
         queue->Submit({
             .command_buffers = {command_buffer},
             .signal_fences = {{fence.get(), 1}},
         }) &&
         fence->Wait(1, timeout);
}

class RHIConformanceTest : public ::testing::TestWithParam<RHIBackend> {};

TEST_P(RHIConformanceTest, DeviceAndCapabilitiesAreConsistent) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  EXPECT_EQ(device->GetBackend(), GetParam());
  EXPECT_FALSE(device->GetDeviceName().empty());
  EXPECT_TRUE(device->SupportsTextureFormat(RHIFormat::R8G8B8A8_UNORM));
  EXPECT_TRUE(device->SupportsTextureFormat(RHIFormat::R8G8B8A8_SRGB));
  EXPECT_TRUE(
      device->SupportsTextureFormat(RHIFormat::R16G16B16A16_SFLOAT));
  EXPECT_TRUE(device->SupportsTextureFormat(RHIFormat::D32_SFLOAT));
  EXPECT_TRUE(HasTextureFormatFeatures(
      device->GetTextureFormatFeatures(RHIFormat::R8G8B8A8_UNORM),
      TextureFormatFeature(RHITextureFormatFeature::Sampled) |
          TextureFormatFeature(RHITextureFormatFeature::TransferSrc) |
          TextureFormatFeature(RHITextureFormatFeature::TransferDst)));
  EXPECT_TRUE(HasTextureFormatFeatures(
      device->GetTextureFormatFeatures(RHIFormat::D32_SFLOAT),
      TextureFormatFeature(RHITextureFormatFeature::Sampled) |
          TextureFormatFeature(RHITextureFormatFeature::DepthAttachment)));
  EXPECT_TRUE(WriteBackendCapabilitiesArtifact(*device));
  EXPECT_EQ(
      ChooseSupportedTextureFormat(
          *device,
          {RHIFormat::R8G8B8A8_UNORM, RHIFormat::B8G8R8A8_UNORM},
          TextureFormatFeature(RHITextureFormatFeature::Sampled),
          RHIFormat::B8G8R8A8_UNORM),
      RHIFormat::R8G8B8A8_UNORM);

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  EXPECT_GE(capabilities.max_color_attachments, 1u);
  if (capabilities.supports_mrt) {
    EXPECT_GE(capabilities.max_color_attachments, 2u);
  }
  if (capabilities.supports_buffer_readback) {
    EXPECT_GT(capabilities.max_storage_buffer_range, 0u);
  }
  EXPECT_GT(capabilities.min_storage_buffer_offset_alignment, 0u);
  if (capabilities.supports_texture_readback) {
    EXPECT_GT(capabilities.max_texture_dimension_2d, 0u);
  }
}

TEST_P(RHIConformanceTest, MemorySnapshotIsInternallyConsistent) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }
  const RHIMemorySnapshot snapshot = device->GetMemorySnapshot();
  if (GetParam() == RHIBackend::WebGPU) {
    // A browser exposes binding limits but no adapter heap budget or
    // allocation statistics. Never present a resource limit as free VRAM.
    EXPECT_FALSE(snapshot.available);
    EXPECT_FALSE(snapshot.allocator_details_available);
    EXPECT_EQ(snapshot.budget_bytes, 0u);
    EXPECT_EQ(snapshot.usage_bytes, 0u);
    return;
  }
  EXPECT_TRUE(snapshot.available);
  EXPECT_GT(snapshot.budget_bytes, 0u);
  if (snapshot.allocator_details_available) {
    EXPECT_LE(snapshot.allocator_allocation_bytes,
              snapshot.allocator_block_bytes);
  }
}

TEST_P(RHIConformanceTest, QueueWaitsAndSignalsMonotonicTimelineValues) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  IRHICommandQueue *queue = device->GetQueue(RHIQueueType::Graphics);
  auto producer = device->CreateCommandBuffer();
  auto consumer = device->CreateCommandBuffer();
  auto producer_fence = device->CreateTimelineFence(0);
  auto completion_fence = device->CreateTimelineFence(0);
  ASSERT_NE(queue, nullptr);
  ASSERT_NE(producer, nullptr);
  ASSERT_NE(consumer, nullptr);
  ASSERT_NE(producer_fence, nullptr);
  ASSERT_NE(completion_fence, nullptr);
  EXPECT_EQ(producer_fence->GetCompletedValue(), 0u);
  EXPECT_EQ(completion_fence->GetCompletedValue(), 0u);

  ASSERT_TRUE(producer->Begin());
  ASSERT_TRUE(producer->End());
  ASSERT_TRUE(consumer->Begin());
  ASSERT_TRUE(consumer->End());

  ASSERT_TRUE(queue->Submit({
      .command_buffers = {producer.get()},
      .signal_fences = {{producer_fence.get(), 3}},
  }));
  ASSERT_TRUE(queue->Submit({
      .command_buffers = {consumer.get()},
      .wait_fences = {{producer_fence.get(), 3}},
      .signal_fences = {{producer_fence.get(), 7},
                        {completion_fence.get(), 11}},
  }));

  ASSERT_TRUE(completion_fence->Wait(11));
  EXPECT_GE(producer_fence->GetCompletedValue(), 7u);
  EXPECT_GE(completion_fence->GetCompletedValue(), 11u);
}

#if defined(__EMSCRIPTEN__)
TEST_P(RHIConformanceTest, RejectsInvalidResourcesAndNonmonotonicSubmission) {
  auto device = CreateInitializedDevice(GetParam());
  ASSERT_TRUE(device);
  EXPECT_FALSE(CreateRHIBuffer(device.get(), {.size = 0}));
  RHITextureDataDesc desc;
  desc.width = desc.height = 8;
  desc.mip_levels = 5;
  EXPECT_FALSE(CreateRHITexture(device.get(), desc));
  auto upload = BeginRHITextureUpload(device.get(), desc);
  ASSERT_TRUE(upload);
  EXPECT_EQ(upload->Poll(), RHITextureUploadStatus::Failed);
  EXPECT_FALSE(upload->TakeTexture());

  auto *queue = device->GetQueue(RHIQueueType::Graphics);
  ASSERT_TRUE(queue);
  auto fence = device->CreateTimelineFence(1);
  auto commands = device->CreateCommandBuffer();
  ASSERT_TRUE(fence && commands && commands->Begin() && commands->End());
  RHISubmitInfo submit;
  submit.command_buffers = {commands.get()};
  submit.signal_fences = {{fence.get(), 3}, {fence.get(), 2}};
  EXPECT_FALSE(queue->Submit(submit));
  EXPECT_EQ(fence->GetCompletedValue(), 1u);
  submit.signal_fences.resize(1);
  ASSERT_TRUE(queue->Submit(submit));
  EXPECT_TRUE(fence->Wait(3));
  EXPECT_EQ(fence->GetCompletedValue(), 3u);
}
#endif

TEST_P(RHIConformanceTest, TimestampQueryPoolRecordsMonotonicTicks) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_timestamp_queries) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report timestamp query support";
  }

  auto query_pool = device->CreateTimestampQueryPool(2);
  ASSERT_NE(query_pool, nullptr);
  EXPECT_EQ(query_pool->GetQueryCount(), 2u);
  EXPECT_GT(query_pool->GetTimestampPeriodNanoseconds(), 0.0);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->ResetTimestampQueries(query_pool.get()));
  ASSERT_TRUE(command_buffer->WriteTimestamp(query_pool.get(), 0));
  ASSERT_TRUE(command_buffer->WriteTimestamp(query_pool.get(), 1));
  ASSERT_TRUE(command_buffer->ResolveTimestampQueries(query_pool.get()));
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::vector<uint64_t> ticks;
  ASSERT_TRUE(query_pool->GetResults(&ticks));
  ASSERT_EQ(ticks.size(), 2u);
  EXPECT_LE(ticks[0], ticks[1]);
}

TEST_P(RHIConformanceTest, BufferUploadAndReadback) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_buffer_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report buffer readback support";
  }

  constexpr std::array<uint8_t, 16> initial = {
      0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
      0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
  auto buffer = CreateRHIBuffer(device.get(), {
      .size = initial.size(),
      .usage = RHIBufferUsage::Storage,
      .structure_stride = sizeof(uint8_t),
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = initial.data(),
      .debug_name = "Conformance upload/readback buffer",
  });
  ASSERT_NE(buffer, nullptr);

  std::array<uint8_t, initial.size()> readback{};
  ASSERT_TRUE(buffer->ReadData(readback.data(), readback.size()));
  EXPECT_EQ(readback, initial);

  constexpr std::array<uint8_t, 4> patch = {0xa0, 0xa1, 0xa2, 0xa3};
  ASSERT_TRUE(buffer->UpdateData(patch.data(), patch.size(), 5));

  std::array<uint8_t, initial.size()> expected = initial;
  std::memcpy(expected.data() + 5, patch.data(), patch.size());
  readback.fill(0);
  ASSERT_TRUE(buffer->ReadData(readback.data(), readback.size()));
  EXPECT_EQ(readback, expected);
}

TEST_P(RHIConformanceTest, TextureUploadAndReadback) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  constexpr uint32_t width = 3;
  constexpr uint32_t height = 2;
  constexpr size_t pixel_size = 4;
  constexpr std::array<uint8_t, width * height * pixel_size> pixels = {
      0x10, 0x11, 0x12, 0xff, 0x20, 0x21, 0x22, 0xff, 0x30, 0x31, 0x32, 0xff,
      0x40, 0x41, 0x42, 0xff, 0x50, 0x51, 0x52, 0xff, 0x60, 0x61, 0x62, 0xff};

  auto texture = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::TransferSrc, pixels.data());
  ASSERT_NE(texture, nullptr);

  std::array<uint8_t, pixels.size()> readback{};
  ASSERT_TRUE(texture->ReadData(readback.data(), readback.size()));
  EXPECT_EQ(readback, pixels);
}

TEST_P(RHIConformanceTest, TextureUploadTicketOwnsSourceUntilCompletion) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }
  if (!device->GetCapabilities().supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  constexpr uint32_t width = 4;
  constexpr uint32_t height = 4;
  std::array<uint8_t, width * height * 4> pixels{};
  for (size_t i = 0; i < pixels.size(); ++i) {
    pixels[i] = static_cast<uint8_t>(i + 1u);
  }
  const auto expected = pixels;

  RHITextureDataDesc desc;
  desc.width = width;
  desc.height = height;
  desc.format = RHIFormat::R8G8B8A8_UNORM;
  desc.usage = RHITextureUsage::Sampled | RHITextureUsage::TransferSrc;
  desc.subresources.push_back({
      .data = pixels.data(),
      .data_size = pixels.size(),
      .width = width,
      .height = height,
  });
  auto upload = BeginRHITextureUpload(device.get(), desc);
  ASSERT_NE(upload, nullptr);

  // A D3D12 copy is only published after the caller observes its fence.
  if (GetParam() == RHIBackend::D3D12) {
    EXPECT_EQ(upload->TakeTexture(), nullptr);
  }
  // Begin owns a staging copy when it returns.
  pixels.fill(0);

  RHITextureUploadStatus status = upload->Poll();
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (status == RHITextureUploadStatus::InProgress &&
         std::chrono::steady_clock::now() < deadline) {
#ifdef __EMSCRIPTEN__
    // Let the browser deliver WebGPU completion callbacks on the main thread.
    emscripten_sleep(0);
#else
    std::this_thread::yield();
#endif
    status = upload->Poll();
  }
  ASSERT_EQ(status, RHITextureUploadStatus::Complete);

  auto texture = upload->TakeTexture();
  ASSERT_NE(texture, nullptr);
  EXPECT_EQ(upload->TakeTexture(), nullptr);
  std::array<uint8_t, expected.size()> readback{};
  ASSERT_TRUE(texture->ReadData(readback.data(), readback.size()));
  EXPECT_EQ(readback, expected);
}

TEST_P(RHIConformanceTest, TextureUploadTicketCanBeReleasedInFlight) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  constexpr uint32_t width = 64;
  constexpr uint32_t height = 64;
  std::vector<uint8_t> pixels(width * height * 4, 0x7f);
  RHITextureDataDesc desc;
  desc.width = width;
  desc.height = height;
  desc.format = RHIFormat::R8G8B8A8_UNORM;
  desc.usage = RHITextureUsage::Sampled;
  desc.subresources.push_back({
      .data = pixels.data(),
      .data_size = pixels.size(),
      .width = width,
      .height = height,
  });

  auto upload = BeginRHITextureUpload(device.get(), desc);
  ASSERT_NE(upload, nullptr);
  upload.reset();
}

TEST_P(RHIConformanceTest, ResourceBarrierUpdatesTextureStateAndAcceptsBuffer) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  auto texture = CreateRHITexture(
      device.get(), 2, 2, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment);
  ASSERT_NE(texture, nullptr);
  auto buffer = CreateRHIBuffer(device.get(), {
      .size = 64,
      .usage = RHIBufferUsage::Storage,
      .structure_stride = sizeof(uint32_t),
      .memory_class = RHIMemoryClass::GpuOnly,
      .debug_name = "Conformance barrier buffer",
  });
  ASSERT_NE(buffer, nullptr);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  ASSERT_EQ(texture->GetState(), RHITextureState::Undefined);

  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->ResourceBarrier(
      {RHITextureBarrier{
          .texture = texture.get(),
          .before_state = RHITextureState::Undefined,
          .after_state = RHITextureState::ColorAttachment,
          .base_layer = 0,
          .layer_count = 1,
      }},
      {}));
  EXPECT_EQ(texture->GetState(), RHITextureState::ColorAttachment);

  ASSERT_TRUE(command_buffer->ResourceBarrier(
      {RHITextureBarrier{
          .texture = texture.get(),
          .before_state = RHITextureState::ColorAttachment,
          .after_state = RHITextureState::ShaderRead,
          .base_layer = 0,
          .layer_count = 0,
      }},
      {RHIBufferBarrier{
          .buffer = buffer.get(),
          .before_state = RHIBufferState::ShaderWrite,
          .after_state = RHIBufferState::ShaderRead,
      }}));
  EXPECT_EQ(texture->GetState(), RHITextureState::ShaderRead);
  ASSERT_TRUE(command_buffer->ResourceBarrier({}, {}));
  ASSERT_TRUE(command_buffer->End());
}

TEST_P(RHIConformanceTest, TextureBarrierUpdatesOnlySelectedMipRange) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  RHITextureDataDesc desc;
  desc.width = 8;
  desc.height = 8;
  desc.mip_levels = 3;
  desc.usage = RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment;
  auto texture = CreateRHITexture(device.get(), desc);
  ASSERT_NE(texture, nullptr);
  ASSERT_EQ(texture->GetMipLevels(), 3u);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->ResourceBarrier(
      {RHITextureBarrier{
          .texture = texture.get(),
          .before_state = RHITextureState::Undefined,
          .after_state = RHITextureState::ShaderRead,
          .base_mip = 1,
          .mip_count = 1,
          .base_layer = 0,
          .layer_count = 1,
      }},
      {}));
  EXPECT_EQ(texture->GetState(0, 0), RHITextureState::Undefined);
  EXPECT_EQ(texture->GetState(0, 1), RHITextureState::ShaderRead);
  EXPECT_EQ(texture->GetState(0, 2), RHITextureState::Undefined);
  ASSERT_TRUE(command_buffer->End());
}

TEST_P(RHIConformanceTest, RecordedFrameCapturesPreserveTwoDistinctExposures) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device)
    GTEST_SKIP() << "No test device";
  if (GetParam() == RHIBackend::Metal)
    GTEST_SKIP() << "Metal uses synchronous same-frame capture";
  // Odd row width exercises native D3D12 copy pitch. Overwrite the source
  // before the fence and read in reverse order to catch late sampling.
  constexpr uint32_t w = 37, h = 11;
  auto image = CreateRHITexture(
      device.get(), w, h, RHIFormat::R8G8B8A8_SRGB,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  ASSERT_NE(image, nullptr);
  auto cmd = device->CreateCommandBuffer();
  ASSERT_NE(cmd, nullptr);
  EXPECT_FALSE(cmd->RecordImageReadback({.texture = image.get()}));
  ASSERT_TRUE(cmd->Begin());
  EXPECT_FALSE(cmd->RecordImageReadback({}));
  std::array<std::unique_ptr<IRHIImageReadback>, 2> copies;
  for (size_t i = 0; i < copies.size(); ++i) {
    ASSERT_TRUE(cmd->ResourceBarrier(
        {{.texture = image.get(), .before_state = image->GetState(0, 0),
          .after_state = RHITextureState::ColorAttachment}}, {}));
    const float color[]{i ? 0.f : 1.f, 0.f, i ? 1.f : 0.f, 1.f};
    ASSERT_TRUE(cmd->BeginTextureRendering(image.get(), nullptr, w, h, color));
    EXPECT_FALSE(cmd->RecordImageReadback({.texture = image.get()}));
    ASSERT_TRUE(cmd->EndTextureRendering(image.get(), nullptr));
    ASSERT_TRUE(cmd->ResourceBarrier(
        {{.texture = image.get(), .before_state = image->GetState(0, 0),
          .after_state = RHITextureState::CopySource}}, {}));
    copies[i] = cmd->RecordImageReadback({.texture = image.get()});
    ASSERT_TRUE(copies[i]);
    EXPECT_EQ(image->GetState(0, 0), RHITextureState::CopySource);
  }
  ASSERT_TRUE(cmd->End());
  ASSERT_TRUE(SubmitAndWait(device.get(), cmd.get()));
  image.reset();
  for (int i : {1, 0}) {
    RHISwapchainCapture out;
    ASSERT_TRUE(copies[i]->Read(out));
    ASSERT_EQ(out.width, w);
    ASSERT_EQ(out.height, h);
    ASSERT_EQ(out.rgba8.size(), w*h*4u);
    for (size_t n = 0; n < out.rgba8.size(); n += 4) {
      ASSERT_EQ(out.rgba8[n], i ? 0 : 255);
      ASSERT_EQ(out.rgba8[n+1], 0);
      ASSERT_EQ(out.rgba8[n+2], i ? 255 : 0);
      ASSERT_EQ(out.rgba8[n+3], 255);
    }
  }
}

TEST_P(RHIConformanceTest, RenderTargetClearAndReadback) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  constexpr uint32_t width = 4;
  constexpr uint32_t height = 3;
  constexpr size_t pixel_size = 4;
  auto texture = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  ASSERT_NE(texture, nullptr);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  constexpr float clear_color[4] = {1.0f, 0.0f, 0.0f, 1.0f};
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->BeginTextureRendering(
      texture.get(), nullptr, width, height, clear_color));
  ASSERT_TRUE(command_buffer->EndTextureRendering(texture.get(), nullptr));
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::vector<uint8_t> readback(width * height * pixel_size, 0);
  ASSERT_TRUE(texture->ReadData(readback.data(), readback.size()));
  std::vector<uint8_t> expected(width * height * pixel_size, 0);
  for (size_t offset = 0; offset < expected.size(); offset += pixel_size) {
    expected[offset + 0] = 0xff;
    expected[offset + 1] = 0x00;
    expected[offset + 2] = 0x00;
    expected[offset + 3] = 0xff;
  }
  if (readback != expected) {
    WriteCurrentRenderTargetMismatchArtifacts(width, height, readback, expected,
                                              "render_target");
    ADD_FAILURE() << "Render target clear/readback image mismatch";
  }
}

TEST_P(RHIConformanceTest, SecondaryCommandBuffersPreserveOrderedRendering) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }
  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_secondary_command_buffers) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report secondary command-buffer support";
  }
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  auto vertex_shader = CreateRHIShader(
      device.get(),
      ConformanceShaderArtifact("depth_test.vert.slang", RHIShaderStage::Vertex,
                                GetParam()));
  auto fragment_shader = CreateRHIShader(
      device.get(),
      ConformanceShaderArtifact("depth_test.frag.slang",
                                RHIShaderStage::Fragment, GetParam()));
  ASSERT_NE(vertex_shader, nullptr);
  ASSERT_NE(fragment_shader, nullptr);
  ASSERT_TRUE(vertex_shader->IsValid());
  ASSERT_TRUE(fragment_shader->IsValid());

  RHIPipelineDesc pipeline_desc{};
  pipeline_desc.vertex_shader = vertex_shader.get();
  pipeline_desc.fragment_shader = fragment_shader.get();
  pipeline_desc.vertex_bindings.push_back({
      .binding = 0,
      .stride = sizeof(ConformanceVertex),
      .input_rate = InputRate::Vertex,
  });
  pipeline_desc.vertex_attributes.push_back({
      .location = 0,
      .semantic = RHIVertexSemantic::Position,
      .binding = 0,
      .offset = offsetof(ConformanceVertex, position),
      .format = RHIFormat::R32G32B32_SFLOAT,
  });
  pipeline_desc.vertex_attributes.push_back({
      .location = 1,
      .semantic = RHIVertexSemantic::Color,
      .binding = 0,
      .offset = offsetof(ConformanceVertex, color),
      .format = RHIFormat::R32G32B32_SFLOAT,
  });
  pipeline_desc.topology = Topology::TriangleList;
  pipeline_desc.cull_mode = CullMode::None;
  pipeline_desc.color_attachments = {
      {.format = RHIFormat::R8G8B8A8_UNORM},
  };
  pipeline_desc.depth_attachment_format = RHIFormat::Undefined;
  pipeline_desc.depth_test_enable = false;
  pipeline_desc.depth_write_enable = false;
  auto pipeline = CreateRHIPipeline(device.get(), pipeline_desc);
  ASSERT_NE(pipeline, nullptr);
  ASSERT_TRUE(pipeline->IsValid());

  constexpr std::array<ConformanceVertex, 12> vertices = {{
      {{-1.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
      {{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
      {{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
      {{-1.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
      {{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
      {{-1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
      {{0.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
      {{1.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
      {{1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
      {{0.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
      {{1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
      {{0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
  }};
  auto vertex_buffer = CreateRHIBuffer(device.get(), {
      .size = sizeof(vertices),
      .usage = RHIBufferUsage::Vertex,
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = vertices.data(),
      .debug_name = "Conformance secondary vertex buffer",
  });
  ASSERT_NE(vertex_buffer, nullptr);

  constexpr uint32_t width = 8;
  constexpr uint32_t height = 8;
  constexpr size_t pixel_size = 4;
  auto color = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  ASSERT_NE(color, nullptr);

  auto primary = device->CreateCommandBuffer();
  RHICommandBufferDesc secondary_desc;
  secondary_desc.level = RHICommandBufferLevel::Secondary;
  auto left = device->CreateCommandBuffer(secondary_desc);
  auto right = device->CreateCommandBuffer(secondary_desc);
  ASSERT_NE(primary, nullptr);
  ASSERT_NE(left, nullptr);
  ASSERT_NE(right, nullptr);
  EXPECT_EQ(primary->GetLevel(), RHICommandBufferLevel::Primary);
  EXPECT_EQ(left->GetLevel(), RHICommandBufferLevel::Secondary);

  constexpr float clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  ASSERT_TRUE(primary->Begin());
  ASSERT_TRUE(primary->BeginTextureRendering(
      color.get(), nullptr, width, height, clear_color, 1.0f,
      RHIRenderingContents::SecondaryCommandBuffers));
  RHICommandBufferBeginInfo secondary_begin;
  secondary_begin.primary = primary.get();
  secondary_begin.rendering.color_attachment_formats = {
      RHIFormat::R8G8B8A8_UNORM};

  for (auto *secondary : {left.get(), right.get()}) {
    ASSERT_TRUE(secondary->Begin(secondary_begin));
    ASSERT_TRUE(secondary->BindPipeline(pipeline.get()));
    ASSERT_TRUE(secondary->SetViewport(0.0f, 0.0f,
                                       static_cast<float>(width),
                                       static_cast<float>(height)));
    ASSERT_TRUE(secondary->SetScissor(0, 0, width, height));
    ASSERT_TRUE(secondary->BindVertexBuffer(0, vertex_buffer.get(), 0));
  }
  ASSERT_TRUE(left->Draw(6, 1, 0, 0));
  ASSERT_TRUE(right->Draw(6, 1, 6, 0));
  ASSERT_TRUE(left->End());
  ASSERT_TRUE(right->End());
  ASSERT_TRUE(primary->ExecuteSecondaryCommandBuffers(
      std::vector<IRHICommandBuffer *>{left.get(), right.get()}));
  ASSERT_TRUE(primary->EndTextureRendering(color.get(), nullptr));
  ASSERT_TRUE(primary->End());
  ASSERT_TRUE(SubmitAndWait(device.get(), primary.get()));

  std::vector<uint8_t> readback(width * height * pixel_size, 0);
  ASSERT_TRUE(color->ReadData(readback.data(), readback.size()));
  const auto pixel = [&](uint32_t x, uint32_t y, uint32_t channel) {
    return readback[(static_cast<size_t>(y) * width + x) * pixel_size +
                    channel];
  };
  EXPECT_EQ(pixel(1, height / 2, 0), 0xff);
  EXPECT_EQ(pixel(1, height / 2, 1), 0x00);
  EXPECT_EQ(pixel(width - 2, height / 2, 0), 0x00);
  EXPECT_EQ(pixel(width - 2, height / 2, 1), 0xff);
}

TEST_P(RHIConformanceTest, ReusesEquivalentSamplerStateWithoutHeapExhaustion) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  constexpr std::array<uint8_t, 4> pixel = {0x40, 0x80, 0xc0, 0xff};
  auto texture = CreateRHITexture(device.get(), 1, 1,
                                  RHIFormat::R8G8B8A8_UNORM,
                                  RHITextureUsage::Sampled, pixel.data());
  ASSERT_NE(texture, nullptr);

  const RHIBindGroupLayoutBinding sampler_binding{
      .set = 0,
      .binding = 0,
      .descriptor_type = RHIDescriptorType::CombinedImageSampler,
      .descriptor_count = 1,
      .stage_flags = ShaderStage::Fragment,
  };
  auto layout = CreateRHIBindGroupLayout(device.get(), {sampler_binding});
  ASSERT_NE(layout, nullptr);
  auto pool = CreateRHIBindGroupPool(
      device.get(), 1, {RHIDescriptorType::CombinedImageSampler});
  ASSERT_NE(pool, nullptr);

  RHISamplerDesc sampler_desc;
  std::vector<std::unique_ptr<IRHISampler>> live_samplers;
  live_samplers.reserve(4096);
  for (size_t index = 0; index < 4096; ++index) {
    auto sampler = CreateRHISampler(device.get(), sampler_desc);
    ASSERT_NE(sampler, nullptr);
    ASSERT_TRUE(sampler->IsValid());
    auto group = pool->AllocateBindGroup(layout.get());
    ASSERT_NE(group, nullptr);
    pool->WriteImageSampler(group.get(), 0, texture.get(), sampler.get());
    pool->FreeBindGroup(group.get());
    live_samplers.push_back(std::move(sampler));
  }
  EXPECT_FALSE(CurrentBackendLogContains("descriptor heap exhausted"));

  live_samplers.clear();
  for (size_t index = 0; index < 9000; ++index) {
    auto sampler = CreateRHISampler(device.get(), sampler_desc);
    ASSERT_NE(sampler, nullptr);
    ASSERT_TRUE(sampler->IsValid());
  }
  EXPECT_FALSE(CurrentBackendLogContains("descriptor heap exhausted"));
}

TEST_P(RHIConformanceTest, CreatesAnisotropicMipSampler) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  RHISamplerDesc sampler_desc;
  sampler_desc.min_filter = RHISamplerFilter::Linear;
  sampler_desc.mag_filter = RHISamplerFilter::Linear;
  sampler_desc.max_anisotropy = 8.0f;
  sampler_desc.max_lod = 8.0f;
  auto sampler = CreateRHISampler(device.get(), sampler_desc);
  ASSERT_NE(sampler, nullptr);
  EXPECT_TRUE(sampler->IsValid());
}

TEST_P(RHIConformanceTest, ExplicitAttachmentOpsClearAndLoadStore) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  constexpr uint32_t width = 3;
  constexpr uint32_t height = 2;
  constexpr size_t pixel_size = 4;
  auto texture = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  ASSERT_NE(texture, nullptr);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->BeginTextureRendering(
      texture.get(), nullptr, width, height,
      RHIAttachmentOps::ClearColorStore(0.0f, 1.0f, 0.0f, 1.0f)));
  ASSERT_TRUE(command_buffer->EndTextureRendering(texture.get(), nullptr));
  ASSERT_TRUE(command_buffer->BeginTextureRendering(
      texture.get(), nullptr, width, height, RHIAttachmentOps::LoadStore()));
  ASSERT_TRUE(command_buffer->EndTextureRendering(texture.get(), nullptr));
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::vector<uint8_t> readback(width * height * pixel_size, 0);
  ASSERT_TRUE(texture->ReadData(readback.data(), readback.size()));
  std::vector<uint8_t> expected(width * height * pixel_size, 0);
  for (size_t offset = 0; offset < expected.size(); offset += pixel_size) {
    expected[offset + 0] = 0x00;
    expected[offset + 1] = 0xff;
    expected[offset + 2] = 0x00;
    expected[offset + 3] = 0xff;
  }
  if (readback != expected) {
    WriteCurrentRenderTargetMismatchArtifacts(width, height, readback, expected,
                                              "explicit_attachment_ops");
    ADD_FAILURE() << "Explicit attachment ops image mismatch";
  }
}

TEST_P(RHIConformanceTest, MultipleRenderTargetsClearAndReadback) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_mrt || capabilities.max_color_attachments < 2) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report MRT support";
  }
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  constexpr uint32_t width = 3;
  constexpr uint32_t height = 2;
  constexpr size_t pixel_size = 4;
  auto color_a = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  auto color_b = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  ASSERT_NE(color_a, nullptr);
  ASSERT_NE(color_b, nullptr);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  constexpr float clear_color[4] = {0.0f, 1.0f, 0.0f, 1.0f};
  std::vector<IRHITexture *> color_textures = {color_a.get(), color_b.get()};
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->BeginTextureRendering(
      color_textures, nullptr, width, height, clear_color));
  ASSERT_TRUE(command_buffer->EndTextureRendering(color_textures, nullptr));
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::vector<uint8_t> expected(width * height * pixel_size, 0);
  for (size_t offset = 0; offset < expected.size(); offset += pixel_size) {
    expected[offset + 0] = 0x00;
    expected[offset + 1] = 0xff;
    expected[offset + 2] = 0x00;
    expected[offset + 3] = 0xff;
  }

  std::vector<uint8_t> readback_a(width * height * pixel_size, 0);
  ASSERT_TRUE(color_a->ReadData(readback_a.data(), readback_a.size()));
  if (readback_a != expected) {
    WriteCurrentRenderTargetMismatchArtifacts(width, height, readback_a,
                                              expected, "mrt0");
    ADD_FAILURE() << "MRT attachment 0 clear/readback image mismatch";
  }

  std::vector<uint8_t> readback_b(width * height * pixel_size, 0);
  ASSERT_TRUE(color_b->ReadData(readback_b.data(), readback_b.size()));
  if (readback_b != expected) {
    WriteCurrentRenderTargetMismatchArtifacts(width, height, readback_b,
                                              expected, "mrt1");
    ADD_FAILURE() << "MRT attachment 1 clear/readback image mismatch";
  }
}

TEST_P(RHIConformanceTest, ShaderWrittenMultipleRenderTargets) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_mrt || capabilities.max_color_attachments < 2) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report MRT support";
  }
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  auto vertex_shader = CreateRHIShader(
      device.get(),
      ConformanceShaderArtifact("depth_test.vert.slang", RHIShaderStage::Vertex,
                                GetParam()));
  auto fragment_shader = CreateRHIShader(
      device.get(),
      ConformanceShaderArtifact("mrt_test.frag.slang", RHIShaderStage::Fragment,
                                GetParam()));
  ASSERT_NE(vertex_shader, nullptr);
  ASSERT_NE(fragment_shader, nullptr);
  ASSERT_TRUE(vertex_shader->IsValid());
  ASSERT_TRUE(fragment_shader->IsValid());

  RHIPipelineDesc pipeline_desc{};
  pipeline_desc.vertex_shader = vertex_shader.get();
  pipeline_desc.fragment_shader = fragment_shader.get();
  pipeline_desc.vertex_bindings.push_back({
      .binding = 0,
      .stride = sizeof(ConformanceVertex),
      .input_rate = InputRate::Vertex,
  });
  pipeline_desc.vertex_attributes.push_back({
      .location = 0,
      .semantic = RHIVertexSemantic::Position,
      .binding = 0,
      .offset = offsetof(ConformanceVertex, position),
      .format = RHIFormat::R32G32B32_SFLOAT,
  });
  pipeline_desc.vertex_attributes.push_back({
      .location = 1,
      .semantic = RHIVertexSemantic::Color,
      .binding = 0,
      .offset = offsetof(ConformanceVertex, color),
      .format = RHIFormat::R32G32B32_SFLOAT,
  });
  pipeline_desc.topology = Topology::TriangleList;
  pipeline_desc.cull_mode = CullMode::None;
  pipeline_desc.color_attachments = {
      {.format = RHIFormat::R8G8B8A8_UNORM},
      {.format = RHIFormat::R8G8B8A8_UNORM},
  };
  pipeline_desc.depth_attachment_format = RHIFormat::Undefined;
  pipeline_desc.depth_test_enable = false;
  pipeline_desc.depth_write_enable = false;
  auto pipeline = CreateRHIPipeline(device.get(), pipeline_desc);
  ASSERT_NE(pipeline, nullptr);
  ASSERT_TRUE(pipeline->IsValid());

  constexpr std::array<ConformanceVertex, 3> vertices = {{
      {{-1.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 1.0f}},
      {{3.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 1.0f}},
      {{-1.0f, 3.0f, 0.0f}, {1.0f, 1.0f, 1.0f}},
  }};
  auto vertex_buffer = CreateRHIBuffer(device.get(), {
      .size = sizeof(ConformanceVertex) * vertices.size(),
      .usage = RHIBufferUsage::Vertex,
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = vertices.data(),
      .debug_name = "Conformance MRT vertex buffer",
  });
  ASSERT_NE(vertex_buffer, nullptr);

  constexpr uint32_t width = 4;
  constexpr uint32_t height = 4;
  constexpr size_t pixel_size = 4;
  auto color_a = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  auto color_b = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  ASSERT_NE(color_a, nullptr);
  ASSERT_NE(color_b, nullptr);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  constexpr float clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  std::vector<IRHITexture *> color_textures = {color_a.get(), color_b.get()};
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->BeginTextureRendering(
      color_textures, nullptr, width, height, clear_color));
  ASSERT_TRUE(command_buffer->BindPipeline(pipeline.get()));
  ASSERT_TRUE(command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width),
                                          static_cast<float>(height)));
  ASSERT_TRUE(command_buffer->SetScissor(0, 0, width, height));
  ASSERT_TRUE(command_buffer->BindVertexBuffer(0, vertex_buffer.get(), 0));
  ASSERT_TRUE(command_buffer->Draw(3, 1, 0, 0));
  ASSERT_TRUE(command_buffer->EndTextureRendering(color_textures, nullptr));
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::vector<uint8_t> expected_red(width * height * pixel_size, 0);
  std::vector<uint8_t> expected_green(width * height * pixel_size, 0);
  for (size_t offset = 0; offset < expected_red.size(); offset += pixel_size) {
    expected_red[offset + 0] = 0xff;
    expected_red[offset + 3] = 0xff;
    expected_green[offset + 1] = 0xff;
    expected_green[offset + 3] = 0xff;
  }

  std::vector<uint8_t> readback_a(width * height * pixel_size, 0);
  ASSERT_TRUE(color_a->ReadData(readback_a.data(), readback_a.size()));
  if (readback_a != expected_red) {
    WriteCurrentRenderTargetMismatchArtifacts(width, height, readback_a,
                                              expected_red, "shader_mrt0");
    ADD_FAILURE() << "Shader-written MRT attachment 0 was not solid red";
  }

  std::vector<uint8_t> readback_b(width * height * pixel_size, 0);
  ASSERT_TRUE(color_b->ReadData(readback_b.data(), readback_b.size()));
  if (readback_b != expected_green) {
    WriteCurrentRenderTargetMismatchArtifacts(width, height, readback_b,
                                              expected_green, "shader_mrt1");
    ADD_FAILURE() << "Shader-written MRT attachment 1 was not solid green";
  }
}

TEST_P(RHIConformanceTest, DepthTargetClearAndReadback) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_depth_sampling ||
      !device->SupportsTextureFormat(RHIFormat::D32_SFLOAT)) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report D32 depth support";
  }
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  constexpr uint32_t width = 3;
  constexpr uint32_t height = 2;
  constexpr float clear_depth = 0.25f;
  auto depth_texture = CreateRHITexture(
      device.get(), width, height, RHIFormat::D32_SFLOAT,
      RHITextureUsage::DepthAttachment | RHITextureUsage::TransferSrc);
  ASSERT_NE(depth_texture, nullptr);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->BeginDepthRendering(depth_texture.get(), 0, width,
                                                  height, clear_depth));
  ASSERT_TRUE(command_buffer->EndDepthRendering(depth_texture.get(), 0));
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::vector<float> readback(width * height, 0.0f);
  ASSERT_TRUE(depth_texture->ReadData(readback.data(),
                                      readback.size() * sizeof(float)));
  for (float value : readback) {
    EXPECT_NEAR(value, clear_depth, 0.0001f);
  }
}

TEST_P(RHIConformanceTest, ExplicitDepthAttachmentOpsClearAndLoadStore) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_depth_sampling ||
      !device->SupportsTextureFormat(RHIFormat::D32_SFLOAT)) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report D32 depth support";
  }
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  constexpr uint32_t width = 3;
  constexpr uint32_t height = 2;
  constexpr float clear_depth = 0.375f;
  auto depth_texture = CreateRHITexture(
      device.get(), width, height, RHIFormat::D32_SFLOAT,
      RHITextureUsage::DepthAttachment | RHITextureUsage::TransferSrc);
  ASSERT_NE(depth_texture, nullptr);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->BeginDepthRendering(
      depth_texture.get(), 0, width, height,
      RHIAttachmentOps::ClearDepthStore(clear_depth)));
  ASSERT_TRUE(command_buffer->EndDepthRendering(depth_texture.get(), 0));
  ASSERT_TRUE(command_buffer->BeginDepthRendering(
      depth_texture.get(), 0, width, height, RHIAttachmentOps::LoadStore()));
  ASSERT_TRUE(command_buffer->EndDepthRendering(depth_texture.get(), 0));
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::vector<float> readback(width * height, 0.0f);
  ASSERT_TRUE(depth_texture->ReadData(readback.data(),
                                      readback.size() * sizeof(float)));
  for (float value : readback) {
    EXPECT_NEAR(value, clear_depth, 0.0001f);
  }
}

TEST_P(RHIConformanceTest, GeometryDepthTestAndWrite) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_depth_sampling ||
      !device->SupportsTextureFormat(RHIFormat::D32_SFLOAT)) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report D32 depth support";
  }
  if (!capabilities.supports_texture_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report texture readback support";
  }

  auto vertex_shader = CreateRHIShader(
      device.get(),
      ConformanceShaderArtifact("depth_test.vert.slang", RHIShaderStage::Vertex,
                                GetParam()));
  auto fragment_shader = CreateRHIShader(
      device.get(),
      ConformanceShaderArtifact("depth_test.frag.slang", RHIShaderStage::Fragment,
                                GetParam()));
  ASSERT_NE(vertex_shader, nullptr);
  ASSERT_NE(fragment_shader, nullptr);
  ASSERT_TRUE(vertex_shader->IsValid());
  ASSERT_TRUE(fragment_shader->IsValid());

  RHIPipelineDesc pipeline_desc{};
  pipeline_desc.vertex_shader = vertex_shader.get();
  pipeline_desc.fragment_shader = fragment_shader.get();
  pipeline_desc.vertex_bindings.push_back({
      .binding = 0,
      .stride = sizeof(ConformanceVertex),
      .input_rate = InputRate::Vertex,
  });
  pipeline_desc.vertex_attributes.push_back({
      .location = 0,
      .semantic = RHIVertexSemantic::Position,
      .binding = 0,
      .offset = offsetof(ConformanceVertex, position),
      .format = RHIFormat::R32G32B32_SFLOAT,
  });
  pipeline_desc.vertex_attributes.push_back({
      .location = 1,
      .semantic = RHIVertexSemantic::Color,
      .binding = 0,
      .offset = offsetof(ConformanceVertex, color),
      .format = RHIFormat::R32G32B32_SFLOAT,
  });
  pipeline_desc.topology = Topology::TriangleList;
  pipeline_desc.cull_mode = CullMode::None;
  pipeline_desc.color_attachments = {
      {.format = RHIFormat::R8G8B8A8_UNORM},
  };
  pipeline_desc.depth_attachment_format = RHIFormat::D32_SFLOAT;
  pipeline_desc.depth_test_enable = true;
  pipeline_desc.depth_write_enable = true;
  pipeline_desc.depth_compare_op = RHIDepthCompareOp::Less;
  auto pipeline = CreateRHIPipeline(device.get(), pipeline_desc);
  ASSERT_NE(pipeline, nullptr);
  ASSERT_TRUE(pipeline->IsValid());

  constexpr std::array<ConformanceVertex, 6> vertices = {{
      {{-1.0f, -1.0f, 0.25f}, {0.0f, 0.0f, 1.0f}},
      {{3.0f, -1.0f, 0.25f}, {0.0f, 0.0f, 1.0f}},
      {{-1.0f, 3.0f, 0.25f}, {0.0f, 0.0f, 1.0f}},
      {{-1.0f, -1.0f, 0.75f}, {1.0f, 0.0f, 0.0f}},
      {{3.0f, -1.0f, 0.75f}, {1.0f, 0.0f, 0.0f}},
      {{-1.0f, 3.0f, 0.75f}, {1.0f, 0.0f, 0.0f}},
  }};
  auto vertex_buffer = CreateRHIBuffer(device.get(), {
      .size = sizeof(ConformanceVertex) * vertices.size(),
      .usage = RHIBufferUsage::Vertex,
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = vertices.data(),
      .debug_name = "Conformance depth vertex buffer",
  });
  ASSERT_NE(vertex_buffer, nullptr);

  constexpr uint32_t width = 8;
  constexpr uint32_t height = 8;
  constexpr size_t pixel_size = 4;
  auto color_texture = CreateRHITexture(
      device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
      RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
          RHITextureUsage::TransferSrc);
  auto depth_texture = CreateRHITexture(
      device.get(), width, height, RHIFormat::D32_SFLOAT,
      RHITextureUsage::DepthAttachment | RHITextureUsage::TransferSrc);
  ASSERT_NE(color_texture, nullptr);
  ASSERT_NE(depth_texture, nullptr);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  constexpr float clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->BeginTextureRendering(color_texture.get(),
                                                    depth_texture.get(), width,
                                                    height, clear_color, 1.0f));
  ASSERT_TRUE(command_buffer->BindPipeline(pipeline.get()));
  ASSERT_TRUE(command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width),
                                          static_cast<float>(height)));
  ASSERT_TRUE(command_buffer->SetScissor(0, 0, width, height));
  ASSERT_TRUE(command_buffer->BindVertexBuffer(0, vertex_buffer.get(), 0));
  ASSERT_TRUE(command_buffer->Draw(3, 1, 0, 0));
  ASSERT_TRUE(command_buffer->Draw(3, 1, 3, 0));
  ASSERT_TRUE(command_buffer->EndTextureRendering(color_texture.get(),
                                                  depth_texture.get()));
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::vector<uint8_t> color_readback(width * height * pixel_size, 0);
  ASSERT_TRUE(
      color_texture->ReadData(color_readback.data(), color_readback.size()));
  const size_t center_pixel =
      (static_cast<size_t>(height / 2) * width + width / 2) * pixel_size;
  if (color_readback[center_pixel + 0] != 0x00 ||
      color_readback[center_pixel + 1] != 0x00 ||
      color_readback[center_pixel + 2] != 0xff ||
      color_readback[center_pixel + 3] != 0xff) {
    std::vector<uint8_t> expected(width * height * pixel_size, 0x00);
    for (size_t offset = 0; offset < expected.size(); offset += pixel_size) {
      expected[offset + 2] = 0xff;
      expected[offset + 3] = 0xff;
    }
    WriteCurrentRenderTargetMismatchArtifacts(width, height, color_readback,
                                              expected, "geometry_depth");
    ADD_FAILURE() << "Depth-tested center pixel was not the near triangle";
  }

  std::vector<float> depth_readback(width * height, 0.0f);
  ASSERT_TRUE(depth_texture->ReadData(depth_readback.data(),
                                      depth_readback.size() * sizeof(float)));
  const float center_depth =
      depth_readback[static_cast<size_t>(height / 2) * width + width / 2];
  EXPECT_NEAR(center_depth, 0.25f, 0.0001f);
}

TEST_P(RHIConformanceTest, ComputeWriteBufferAndReadback) {
  auto device = CreateInitializedDevice(GetParam());
  if (!device) {
    GTEST_SKIP() << "Could not initialize " << GetRHIBackendName(GetParam())
                 << " device";
  }

  const RHIBackendCapabilities capabilities = device->GetCapabilities();
  if (!capabilities.supports_compute) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report compute support";
  }
  if (!capabilities.supports_buffer_readback) {
    GTEST_SKIP() << GetRHIBackendName(GetParam())
                 << " does not report buffer readback support";
  }

  auto compute_shader = CreateRHIShader(
      device.get(),
      ConformanceShaderArtifact("compute_write.comp.slang",
                                RHIShaderStage::Compute, GetParam()));
  ASSERT_NE(compute_shader, nullptr);
  ASSERT_TRUE(compute_shader->IsValid());

  RHIPipelineDesc pipeline_desc{};
  pipeline_desc.compute_shader = compute_shader.get();
  const RHIBindGroupLayoutBinding storage_binding{
      .set = 0,
      .binding = 0,
      .descriptor_type = RHIDescriptorType::ReadWriteStorageBuffer,
      .descriptor_count = 1,
      .stage_flags = ShaderStage::Compute,
  };
  pipeline_desc.bind_group_bindings.push_back(storage_binding);
  auto pipeline = CreateRHIPipeline(device.get(), pipeline_desc);
  ASSERT_NE(pipeline, nullptr);
  ASSERT_TRUE(pipeline->IsValid());

  auto bind_group_layout =
      CreateRHIBindGroupLayout(device.get(), {storage_binding});
  ASSERT_NE(bind_group_layout, nullptr);
  ASSERT_TRUE(bind_group_layout->IsValid());
  ASSERT_EQ(bind_group_layout->GetBindings().size(), 1u);
  EXPECT_EQ(bind_group_layout->GetBindings()[0].binding, 0u);
  EXPECT_EQ(bind_group_layout->GetBindings()[0].descriptor_type,
            RHIDescriptorType::ReadWriteStorageBuffer);

  auto bind_group_pool = CreateRHIBindGroupPool(
      device.get(), 1, {RHIDescriptorType::ReadWriteStorageBuffer});
  ASSERT_NE(bind_group_pool, nullptr);
  auto bind_group = bind_group_pool->AllocateBindGroup(bind_group_layout.get());
  ASSERT_NE(bind_group, nullptr);

  constexpr size_t value_count = 16;
  std::array<uint32_t, value_count> initial{};
  auto buffer = CreateRHIBuffer(device.get(), {
      .size = sizeof(uint32_t) * initial.size(),
      .usage = RHIBufferUsage::Storage,
      .structure_stride = sizeof(uint32_t),
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = initial.data(),
      .debug_name = "Conformance compute storage buffer",
  });
  ASSERT_NE(buffer, nullptr);
  bind_group_pool->WriteBuffer(bind_group.get(), 0, buffer.get(), 0,
                               buffer->GetSize(),
                               RHIDescriptorType::ReadWriteStorageBuffer);

  auto command_buffer = device->CreateCommandBuffer();
  ASSERT_NE(command_buffer, nullptr);
  ASSERT_TRUE(command_buffer->Begin());
  ASSERT_TRUE(command_buffer->BindPipeline(pipeline.get()));
  ASSERT_TRUE(
      command_buffer->BindBindGroup(pipeline.get(), bind_group.get(), 0));
  ASSERT_TRUE(command_buffer->Dispatch(2, 1, 1));
  ASSERT_TRUE(command_buffer->ComputeMemoryBarrier());
  ASSERT_TRUE(command_buffer->End());

  ASSERT_TRUE(SubmitAndWait(device.get(), command_buffer.get()));

  std::array<uint32_t, value_count> readback{};
  ASSERT_TRUE(buffer->ReadData(readback.data(), sizeof(readback)));
  for (size_t i = 0; i < readback.size(); ++i) {
    EXPECT_EQ(readback[i], static_cast<uint32_t>(i * 3 + 7));
  }
}

INSTANTIATE_TEST_SUITE_P(CompiledBackends, RHIConformanceTest,
                         ::testing::ValuesIn(GetSupportedRHIBackends()),
                         BackendTestName);

} // namespace
} // namespace leisure

int main(int argc, char **argv) {
  const std::filesystem::path artifact_dir =
      leisure::ExtractArtifactDir(&argc, argv);
  leisure::g_artifact_dir = artifact_dir;
  ::testing::InitGoogleTest(&argc, argv);
  std::shared_ptr<spdlog::sinks::sink> conformance_log_sink;
  if (!artifact_dir.empty()) {
    conformance_log_sink = leisure::InstallConformanceLogSink();
  }
  if (!artifact_dir.empty()) {
    ::testing::UnitTest::GetInstance()->listeners().Append(
        new leisure::ConformanceSummaryListener(artifact_dir));
  }
  const int result = RUN_ALL_TESTS();
  leisure::RemoveConformanceLogSink(conformance_log_sink);
  conformance_log_sink.reset();
  return result;
}
