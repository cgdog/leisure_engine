#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

using namespace leisure;

namespace {

constexpr int kMinObjectCount = 512;
constexpr int kMaxObjectCount = 8192;
constexpr int kDefaultObjectCount = 4096;
constexpr int kBenchmarkObjectCount = 4096;
constexpr uint32_t kBenchmarkWarmupFrames = 30;
constexpr uint32_t kBenchmarkEdgeSampleFrames = 60;
constexpr uint32_t kBenchmarkCenterSampleFrames = 120;
constexpr uint32_t kBenchmarkSamplesPerMode = 120;

enum class BenchmarkPhase {
  Idle,
  FirstSerialWarmup,
  FirstSerialSample,
  ParallelWarmup,
  ParallelSample,
  FinalSerialWarmup,
  FinalSerialSample,
  Complete,
};

struct RenderWorkSignature {
  size_t source_draw_count = 0;
  size_t visible_draw_count = 0;
  size_t submitted_draw_count = 0;
  size_t instanced_batch_count = 0;
  size_t instanced_instance_count = 0;
  size_t draw_reduction_count = 0;

  bool operator==(const RenderWorkSignature &) const = default;
};

struct BenchmarkSamples {
  uint32_t count = 0;
  double cpu_frame_time_ms = 0.0;
  double scene_extraction_cpu_time_ms = 0.0;
  double render_frame_cpu_time_ms = 0.0;
  double visibility_prepare_cpu_time_ms = 0.0;
  double auto_instancing_cpu_time_ms = 0.0;
  double command_prepare_cpu_time_ms = 0.0;
  double command_record_cpu_time_ms = 0.0;
  double command_record_wait_time_ms = 0.0;
  double secondary_command_buffer_count = 0.0;
  RenderWorkSignature signature;
  bool signature_initialized = false;
  bool signature_stable = true;
  bool expected_path_used = true;

  double Average(double total) const {
    return count > 0 ? total / static_cast<double>(count) : 0.0;
  }
};

double FindCpuScopeTime(const PerformanceSnapshot &snapshot,
                        const char *scope_name) {
  for (const PerformanceCpuScopeTiming &scope : snapshot.cpu_scope_timings) {
    if (scope.scope_name == scope_name) {
      return scope.cpu_time_ms;
    }
  }
  return 0.0;
}

RenderWorkSignature MakeRenderWorkSignature(
    const RenderThreadingStats &stats) {
  return {
      .source_draw_count = stats.source_draw_count,
      .visible_draw_count = stats.visible_draw_count,
      .submitted_draw_count = stats.submitted_draw_count,
      .instanced_batch_count = stats.instanced_batch_count,
      .instanced_instance_count = stats.instanced_instance_count,
      .draw_reduction_count = stats.draw_reduction_count,
  };
}

class ControlledBenchmark {
public:
  void Start(Engine &engine, bool exit_when_complete) {
    serial_ = BenchmarkSamples{};
    parallel_ = BenchmarkSamples{};
    phase_ = BenchmarkPhase::FirstSerialWarmup;
    phase_frame_ = 0;
    exit_when_complete_ = exit_when_complete;
    engine.SetMultithreadedRenderingEnabled(false);
  }

  void Update(Engine &engine) {
    if (phase_ == BenchmarkPhase::Idle ||
        phase_ == BenchmarkPhase::Complete) {
      return;
    }

    const bool expect_parallel = phase_ == BenchmarkPhase::ParallelWarmup ||
                                 phase_ == BenchmarkPhase::ParallelSample;
    const RenderThreadingStats stats = engine.GetRenderThreadingStats();
    if (stats.requested_enabled != expect_parallel) {
      return;
    }

    const bool warming_up =
        phase_ == BenchmarkPhase::FirstSerialWarmup ||
        phase_ == BenchmarkPhase::ParallelWarmup ||
        phase_ == BenchmarkPhase::FinalSerialWarmup;
    ++phase_frame_;
    if (warming_up) {
      if (phase_frame_ >= kBenchmarkWarmupFrames) {
        if (phase_ == BenchmarkPhase::FirstSerialWarmup) {
          phase_ = BenchmarkPhase::FirstSerialSample;
        } else if (phase_ == BenchmarkPhase::ParallelWarmup) {
          phase_ = BenchmarkPhase::ParallelSample;
        } else {
          phase_ = BenchmarkPhase::FinalSerialSample;
        }
        phase_frame_ = 0;
      }
      return;
    }

    const PerformanceStats *performance = engine.GetPerformanceStats();
    if (!performance) {
      return;
    }
    BenchmarkSamples &samples = expect_parallel ? parallel_ : serial_;
    const PerformanceSnapshot &snapshot = performance->GetSnapshot();
    const RenderWorkSignature signature = MakeRenderWorkSignature(stats);
    if (!samples.signature_initialized) {
      samples.signature = signature;
      samples.signature_initialized = true;
    } else if (!(samples.signature == signature)) {
      samples.signature_stable = false;
    }
    samples.expected_path_used &=
        expect_parallel ? stats.active : !stats.active;
    ++samples.count;
    samples.cpu_frame_time_ms += snapshot.cpu_frame_time_ms;
    samples.scene_extraction_cpu_time_ms +=
        FindCpuScopeTime(snapshot, "SceneUpdateAndExtraction");
    samples.render_frame_cpu_time_ms +=
        FindCpuScopeTime(snapshot, "RenderFrame");
    samples.visibility_prepare_cpu_time_ms += stats.prepare_cpu_time_ms;
    samples.auto_instancing_cpu_time_ms +=
        stats.auto_instancing_cpu_time_ms;
    samples.command_prepare_cpu_time_ms +=
        stats.command_prepare_cpu_time_ms;
    samples.command_record_cpu_time_ms += stats.command_record_cpu_time_ms;
    samples.command_record_wait_time_ms +=
        stats.command_record_wait_time_ms;
    samples.secondary_command_buffer_count +=
        static_cast<double>(stats.secondary_command_buffer_count);

    const uint32_t phase_sample_count =
        phase_ == BenchmarkPhase::ParallelSample
            ? kBenchmarkCenterSampleFrames
            : kBenchmarkEdgeSampleFrames;
    if (phase_frame_ < phase_sample_count) {
      return;
    }
    if (phase_ == BenchmarkPhase::FirstSerialSample) {
      phase_ = BenchmarkPhase::ParallelWarmup;
      phase_frame_ = 0;
      engine.SetMultithreadedRenderingEnabled(true);
      return;
    }
    if (phase_ == BenchmarkPhase::ParallelSample) {
      phase_ = BenchmarkPhase::FinalSerialWarmup;
      phase_frame_ = 0;
      engine.SetMultithreadedRenderingEnabled(false);
      return;
    }

    phase_ = BenchmarkPhase::Complete;
    if (exit_when_complete_) {
      engine.RequestShutdown();
    }
  }

  bool IsRunning() const {
    return phase_ != BenchmarkPhase::Idle &&
           phase_ != BenchmarkPhase::Complete;
  }

  bool HasResult() const { return phase_ == BenchmarkPhase::Complete; }

  bool IsSampling() const {
    return phase_ == BenchmarkPhase::FirstSerialSample ||
           phase_ == BenchmarkPhase::ParallelSample ||
           phase_ == BenchmarkPhase::FinalSerialSample;
  }

  uint32_t PhaseTargetFrames() const {
    if (!IsSampling()) {
      return kBenchmarkWarmupFrames;
    }
    return phase_ == BenchmarkPhase::ParallelSample
               ? kBenchmarkCenterSampleFrames
               : kBenchmarkEdgeSampleFrames;
  }

  bool IsComparable() const {
    const bool uses_independent_draws =
        serial_.signature.visible_draw_count ==
            serial_.signature.submitted_draw_count &&
        serial_.signature.instanced_batch_count == 0 &&
        serial_.signature.instanced_instance_count == 0 &&
        serial_.signature.draw_reduction_count == 0;
    return HasResult() && serial_.count == kBenchmarkSamplesPerMode &&
           parallel_.count == kBenchmarkSamplesPerMode &&
           serial_.signature_initialized && parallel_.signature_initialized &&
           serial_.signature_stable && parallel_.signature_stable &&
           serial_.expected_path_used && parallel_.expected_path_used &&
           serial_.signature == parallel_.signature &&
           uses_independent_draws;
  }

  const char *PhaseName() const {
    switch (phase_) {
    case BenchmarkPhase::Idle:
      return "Idle";
    case BenchmarkPhase::FirstSerialWarmup:
      return "First single-threaded warm-up";
    case BenchmarkPhase::FirstSerialSample:
      return "First single-threaded sample";
    case BenchmarkPhase::ParallelWarmup:
      return "Multithreaded warm-up";
    case BenchmarkPhase::ParallelSample:
      return "Multithreaded sample";
    case BenchmarkPhase::FinalSerialWarmup:
      return "Final single-threaded warm-up";
    case BenchmarkPhase::FinalSerialSample:
      return "Final single-threaded sample";
    case BenchmarkPhase::Complete:
      return "Complete";
    }
    return "Unknown";
  }

  uint32_t PhaseFrame() const { return phase_frame_; }
  const BenchmarkSamples &Serial() const { return serial_; }
  const BenchmarkSamples &Parallel() const { return parallel_; }

private:
  BenchmarkPhase phase_ = BenchmarkPhase::Idle;
  uint32_t phase_frame_ = 0;
  bool exit_when_complete_ = false;
  BenchmarkSamples serial_;
  BenchmarkSamples parallel_;
};

double CpuFrameAverage(const BenchmarkSamples &samples) {
  return samples.Average(samples.cpu_frame_time_ms);
}

double CpuFrameSpeedup(const ControlledBenchmark &benchmark) {
  const double parallel_ms = CpuFrameAverage(benchmark.Parallel());
  return parallel_ms > 0.0
             ? CpuFrameAverage(benchmark.Serial()) / parallel_ms
             : 0.0;
}

double VisibilityPrepareSpeedup(const ControlledBenchmark &benchmark) {
  const BenchmarkSamples &serial = benchmark.Serial();
  const BenchmarkSamples &parallel = benchmark.Parallel();
  const double parallel_ms =
      parallel.Average(parallel.visibility_prepare_cpu_time_ms);
  return parallel_ms > 0.0
             ? serial.Average(serial.visibility_prepare_cpu_time_ms) /
                   parallel_ms
             : 0.0;
}

double RenderFrameSpeedup(const ControlledBenchmark &benchmark) {
  const BenchmarkSamples &serial = benchmark.Serial();
  const BenchmarkSamples &parallel = benchmark.Parallel();
  const double parallel_ms =
      parallel.Average(parallel.render_frame_cpu_time_ms);
  return parallel_ms > 0.0
             ? serial.Average(serial.render_frame_cpu_time_ms) / parallel_ms
             : 0.0;
}

bool WriteBenchmarkReport(const std::filesystem::path &path,
                          const ControlledBenchmark &benchmark,
                          std::string *error_message) {
  std::error_code error;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
      if (error_message) {
        *error_message = "Failed to create benchmark report directory: " +
                         error.message();
      }
      return false;
    }
  }
  std::ofstream output(path);
  if (!output) {
    if (error_message) {
      *error_message = "Failed to open benchmark report: " + path.string();
    }
    return false;
  }

  const BenchmarkSamples &serial = benchmark.Serial();
  const BenchmarkSamples &parallel = benchmark.Parallel();
  auto average = [](const BenchmarkSamples &samples, double value) {
    return samples.Average(value);
  };
  output << std::fixed << std::setprecision(4);
  output << "{\n";
  output << "  \"schema_version\": 4,\n";
  output << "  \"comparable\": "
         << (benchmark.IsComparable() ? "true" : "false") << ",\n";
  output << "  \"cpu_frame_speedup\": " << CpuFrameSpeedup(benchmark)
         << ",\n";
  output << "  \"visibility_prepare_speedup\": "
         << VisibilityPrepareSpeedup(benchmark) << ",\n";
  output << "  \"render_frame_speedup\": "
         << RenderFrameSpeedup(benchmark) << ",\n";
  output << "  \"automatic_instancing_enabled\": false,\n";
  output << "  \"single_threaded\": {\n";
  output << "    \"samples\": " << serial.count << ",\n";
  output << "    \"cpu_frame_time_ms\": " << CpuFrameAverage(serial)
         << ",\n";
  output << "    \"scene_extraction_cpu_time_ms\": "
         << average(serial, serial.scene_extraction_cpu_time_ms) << ",\n";
  output << "    \"render_frame_cpu_time_ms\": "
         << average(serial, serial.render_frame_cpu_time_ms) << ",\n";
  output << "    \"visibility_prepare_cpu_time_ms\": "
         << average(serial, serial.visibility_prepare_cpu_time_ms) << ",\n";
  output << "    \"auto_instancing_cpu_time_ms\": "
         << average(serial, serial.auto_instancing_cpu_time_ms) << ",\n";
  output << "    \"command_prepare_cpu_time_ms\": "
         << average(serial, serial.command_prepare_cpu_time_ms) << ",\n";
  output << "    \"command_record_cpu_time_ms\": "
         << average(serial, serial.command_record_cpu_time_ms) << ",\n";
  output << "    \"secondary_command_buffers\": "
         << average(serial, serial.secondary_command_buffer_count) << "\n";
  output << "  },\n";
  output << "  \"multithreaded\": {\n";
  output << "    \"samples\": " << parallel.count << ",\n";
  output << "    \"cpu_frame_time_ms\": " << CpuFrameAverage(parallel)
         << ",\n";
  output << "    \"scene_extraction_cpu_time_ms\": "
         << average(parallel, parallel.scene_extraction_cpu_time_ms) << ",\n";
  output << "    \"render_frame_cpu_time_ms\": "
         << average(parallel, parallel.render_frame_cpu_time_ms) << ",\n";
  output << "    \"visibility_prepare_cpu_time_ms\": "
         << average(parallel, parallel.visibility_prepare_cpu_time_ms)
         << ",\n";
  output << "    \"auto_instancing_cpu_time_ms\": "
         << average(parallel, parallel.auto_instancing_cpu_time_ms) << ",\n";
  output << "    \"command_prepare_cpu_time_ms\": "
         << average(parallel, parallel.command_prepare_cpu_time_ms) << ",\n";
  output << "    \"command_record_cpu_time_ms\": "
         << average(parallel, parallel.command_record_cpu_time_ms) << ",\n";
  output << "    \"command_record_wait_time_ms\": "
         << average(parallel, parallel.command_record_wait_time_ms) << ",\n";
  output << "    \"secondary_command_buffers\": "
         << average(parallel, parallel.secondary_command_buffer_count) << "\n";
  output << "  },\n";
  const RenderWorkSignature &signature = serial.signature;
  output << "  \"render_work\": {\n";
  output << "    \"source_draws\": " << signature.source_draw_count << ",\n";
  output << "    \"visible_draws\": " << signature.visible_draw_count
         << ",\n";
  output << "    \"submitted_draws\": " << signature.submitted_draw_count
         << ",\n";
  output << "    \"instanced_batches\": "
         << signature.instanced_batch_count << ",\n";
  output << "    \"instanced_objects\": "
         << signature.instanced_instance_count << ",\n";
  output << "    \"draw_reduction\": " << signature.draw_reduction_count
         << "\n";
  output << "  }\n";
  output << "}\n";
  if (!output) {
    if (error_message) {
      *error_message = "Failed to write benchmark report: " + path.string();
    }
    return false;
  }
  return true;
}

Material MakeMaterial(ShaderHandle shader, const Vec4 &color) {
  Material material;
  material.SetShader(shader);
  material.SetVector4(leisure::ParameterId::Literal("baseColor"), color);
  return material;
}

Vec4 MakeObjectColor(int index, int columns, int rows) {
  (void)rows;
  const int x = index % columns;
  const int z = index / columns;
  constexpr int kPaletteColumns = 4;
  constexpr int kPaletteRows = 4;
  const float u = static_cast<float>(x % kPaletteColumns) /
                  static_cast<float>(kPaletteColumns - 1);
  const float v = static_cast<float>(z % kPaletteRows) /
                  static_cast<float>(kPaletteRows - 1);
  return Vec4(0.20f + 0.65f * u, 0.35f + 0.45f * v,
              0.82f - 0.35f * u + 0.18f * v, 1.0f);
}

std::vector<int> MakeCenteredGridOrder(int columns, int rows, int count) {
  std::vector<int> order(static_cast<size_t>(count));
  std::iota(order.begin(), order.end(), 0);

  const float center_x = static_cast<float>(columns - 1) * 0.5f;
  const float center_z = static_cast<float>(rows - 1) * 0.5f;
  std::stable_sort(order.begin(), order.end(), [&](int lhs, int rhs) {
    const int lhs_x = lhs % columns;
    const int lhs_z = lhs / columns;
    const int rhs_x = rhs % columns;
    const int rhs_z = rhs / columns;
    const float lhs_dx = static_cast<float>(lhs_x) - center_x;
    const float lhs_dz = static_cast<float>(lhs_z) - center_z;
    const float rhs_dx = static_cast<float>(rhs_x) - center_x;
    const float rhs_dz = static_cast<float>(rhs_z) - center_z;
    return lhs_dx * lhs_dx + lhs_dz * lhs_dz <
           rhs_dx * rhs_dx + rhs_dz * rhs_dz;
  });

  return order;
}

void ApplyObjectVisibility(Scene *scene,
                           const std::vector<SceneNodeHandle> &objects,
                           int active_count) {
  const size_t visible_count = static_cast<size_t>(std::max(0, active_count));
  for (size_t i = 0; i < objects.size(); ++i) {
    SceneNode *node = scene->GetNode(objects[i]);
    if (node) {
      node->SetVisible(i < visible_count);
    }
  }
}

} // namespace

int main(int argc, char *argv[]) {
  const examples::ExampleRuntimeOptions runtime_options =
      examples::ParseExampleRuntimeOptions(argc, argv);
  if (!runtime_options.valid) {
    std::cerr << runtime_options.error_message << "\n";
    return -1;
  }
  examples::ExampleRuntime runtime(runtime_options);
  const bool request_multithreaded =
      std::find(runtime_options.positional_args.begin(),
                runtime_options.positional_args.end(),
                "--enable-multithreaded-rendering") !=
      runtime_options.positional_args.end();
  bool run_cli_benchmark =
      std::find(runtime_options.positional_args.begin(),
                runtime_options.positional_args.end(), "--benchmark-ab") !=
      runtime_options.positional_args.end();
  std::filesystem::path benchmark_report_path;
  constexpr const char *kBenchmarkReportPrefix = "--benchmark-ab-report=";
  for (const std::string &argument : runtime_options.positional_args) {
    if (argument.starts_with(kBenchmarkReportPrefix)) {
      benchmark_report_path =
          argument.substr(std::char_traits<char>::length(
              kBenchmarkReportPrefix));
      run_cli_benchmark = true;
    }
  }
  const bool start_multithreaded =
      request_multithreaded && !run_cli_benchmark;

  EngineConfig config;
  config.window_title = "Leisure Engine - Multithreaded Rendering";
  config.window_width = 1440;
  config.window_height = 900;
  // This is a performance comparison example. Keep presentation uncapped and
  // disable validation so Vulkan and D3D12 measure the same release workload.
  config.presentation_policy =
      PresentationPolicy::UncappedAllowTearing;
  config.enable_graphics_debug_validation = false;
  config.enable_tool_ui = true;
  config.enable_performance_stats = true;
  config.render_threading.enabled = start_multithreaded;
  config.render_threading.worker_count = 0;
  config.render_threading.min_draws_per_job = 128;
  config.render_threading.max_jobs_per_pass = 64;
  config.render_threading.record_secondary_command_buffers = true;
  config.render_threading.min_draws_per_recording_job = 64;
  config.render_threading.max_secondary_command_buffers_per_pass = 8;

  examples::ApplyExampleRuntimeOptions(runtime.Options(), &config);
  Engine engine;
  if (!engine.Initialize(config)) {
    return -1;
  }

  IRenderer *renderer = engine.GetRenderer();
  RenderAssetManager *assets = engine.GetRenderAssets();
  Scene *scene = engine.GetScene();
  IWindow *window = engine.GetWindow();
  InputSystem *input = engine.GetInputSystem();
  scene->SetAutoRenderViewEnabled(false);
  // This example measures worker visibility and native command recording.
  // Keep every visible object as one submitted draw in both A/B phases.
  renderer->SetAutomaticInstancingEnabled(false);

  auto shader =
      assets->LoadShader(
          "game://multithreaded_rendering/shaders/multithreaded_color.leshader");
  if (shader == INVALID_SHADER) {
    return -1;
  }

  const MeshHandle cube = assets->CreateProceduralMesh(PrimitiveMeshType::Cube);
  const MeshHandle sphere =
      assets->CreateProceduralMesh(PrimitiveMeshType::Sphere);
  if (cube == INVALID_MESH || sphere == INVALID_MESH) {
    return -1;
  }

  constexpr int kColumns = 160;
  constexpr int kRows = (kMaxObjectCount + kColumns - 1) / kColumns;
  const std::vector<int> grid_order =
      MakeCenteredGridOrder(kColumns, kRows, kMaxObjectCount);
  constexpr int palette_side = 4;
  std::vector<MaterialHandle> palette_materials(
      static_cast<size_t>(palette_side * palette_side));
  for (int z = 0; z < palette_side; ++z) {
    for (int x = 0; x < palette_side; ++x) {
      const int palette_index = z * palette_side + x;
      palette_materials[static_cast<size_t>(palette_index)] =
          assets->CreateMaterialHandle(
              MakeMaterial(shader, MakeObjectColor(
                                       palette_index, palette_side,
                                       palette_side)));
    }
  }

  int active_object_count = run_cli_benchmark ? kBenchmarkObjectCount
                                               : kDefaultObjectCount;
  bool animate_objects = false;
  bool frustum_culling = true;
  bool applied_frustum_culling = frustum_culling;
  std::vector<SceneNodeHandle> objects;
  objects.reserve(kMaxObjectCount);
  auto ensure_object_capacity = [&](int requested_count) {
    const int target_count =
        std::clamp(requested_count, kMinObjectCount, kMaxObjectCount);
    while (static_cast<int>(objects.size()) < target_count) {
      const int index = static_cast<int>(objects.size());
      const int grid_index = grid_order[static_cast<size_t>(index)];
      const int x = grid_index % kColumns;
      const int z = grid_index / kColumns;
      const float fx =
          static_cast<float>(x) - static_cast<float>(kColumns - 1) * 0.5f;
      const float fz =
          static_cast<float>(z) - static_cast<float>(kRows - 1) * 0.5f;
      const bool use_sphere = (x + z) % 7 == 0;

      SceneNode *node = scene->CreateNodeForSetup("render_stress_object");
      MeshRenderer *mesh_renderer = node->AddComponent<MeshRenderer>();
      mesh_renderer->SetMesh(use_sphere ? sphere : cube);
      const int palette_index =
          (z % palette_side) * palette_side + (x % palette_side);
      mesh_renderer->SetMaterialHandle(
          palette_materials[static_cast<size_t>(palette_index)]);
      mesh_renderer->SetFrustumCullingEnabled(frustum_culling);
      node->GetTransform().SetPosition(Vec3(
          fx * 1.15f, 0.35f * std::sin(fx * 0.27f + fz * 0.19f), fz * 1.15f));
      node->GetTransform().SetScale(Vec3(use_sphere ? 0.64f : 0.56f));
      objects.push_back(node->GetHandle());
    }
  };
  ensure_object_capacity(active_object_count);

  int applied_object_count = active_object_count;
  bool multithreaded_rendering = start_multithreaded;
  int worker_count = 0;
  int min_draws_per_job = 128;
  int max_jobs_per_pass = 64;
  int min_draws_per_recording_job = 64;
  int max_secondary_command_buffers = 8;

  Camera::Config camera_config;
  camera_config.position = Vec3(0.0f, 54.0f, 86.0f);
  camera_config.fov = Radians(52.0f);
  camera_config.near_plane = 0.1f;
  camera_config.far_plane = 220.0f;
  Camera camera(camera_config);
  camera.LookAt(Vec3(0.0f, 0.0f, 0.0f));

  auto reset_camera = [&]() {
    camera.SetPosition(Vec3(0.0f, 54.0f, 86.0f));
    camera.LookAt(Vec3(0.0f, 0.0f, 0.0f));
  };

  ControlledBenchmark benchmark;
  if (run_cli_benchmark) {
    animate_objects = false;
    reset_camera();
    benchmark.Start(engine, true);
    multithreaded_rendering = false;
  }

  ApplicationCallbacks application;
  application.on_tool_ui = ([&](ToolUI &ui) {
    ui.SetNextWindowSize(520.0f, 0.0f);
    if (ui.BeginWindow("Multithreaded Rendering")) {
      ui.BeginDisabled(benchmark.IsRunning());
      if (ui.Checkbox("Enable multithreaded rendering",
                      &multithreaded_rendering)) {
        engine.SetMultithreadedRenderingEnabled(multithreaded_rendering);
      }
      if (ui.SliderInt("Object count", &active_object_count, kMinObjectCount,
                       kMaxObjectCount)) {
        active_object_count =
            std::clamp(active_object_count, kMinObjectCount, kMaxObjectCount);
        ensure_object_capacity(active_object_count);
        ApplyObjectVisibility(scene, objects, active_object_count);
        applied_object_count = active_object_count;
      }
      ui.Checkbox("Frustum culling", &frustum_culling);
      ui.Checkbox("Animate objects", &animate_objects);
      bool threading_config_changed = false;
      threading_config_changed |=
          ui.SliderInt("Worker count", &worker_count, 0, 32);
      threading_config_changed |=
          ui.SliderInt("Min draws per job", &min_draws_per_job, 32, 1024);
      threading_config_changed |=
          ui.SliderInt("Max jobs per pass", &max_jobs_per_pass, 2, 128);
      threading_config_changed |= ui.SliderInt(
          "Min draws per command job", &min_draws_per_recording_job, 8, 512);
      threading_config_changed |= ui.SliderInt(
          "Max secondary lists", &max_secondary_command_buffers, 1, 32);
      if (threading_config_changed) {
        RenderThreadingConfig threading = engine.GetRenderThreadingConfig();
        threading.worker_count =
            static_cast<uint32_t>(std::max(0, worker_count));
        threading.min_draws_per_job =
            static_cast<uint32_t>(std::max(1, min_draws_per_job));
        threading.max_jobs_per_pass =
            static_cast<uint32_t>(std::max(1, max_jobs_per_pass));
        threading.min_draws_per_recording_job = static_cast<uint32_t>(
            std::max(1, min_draws_per_recording_job));
        threading.max_secondary_command_buffers_per_pass =
            static_cast<uint32_t>(
                std::max(1, max_secondary_command_buffers));
        engine.SetRenderThreadingConfig(threading);
        multithreaded_rendering = engine.IsMultithreadedRenderingEnabled();
      }
      if (ui.Button("Reset camera")) {
        reset_camera();
      }
      ui.EndDisabled();

      ui.Separator();
      ui.Text("Automatic instancing: disabled for this example");
      if (!benchmark.IsRunning() &&
          ui.Button(benchmark.HasResult() ? "Run fair stress A/B again"
                                          : "Run independent-draw A/B (4k)")) {
        animate_objects = false;
        reset_camera();
        active_object_count = kBenchmarkObjectCount;
        ensure_object_capacity(active_object_count);
        ApplyObjectVisibility(scene, objects, active_object_count);
        applied_object_count = active_object_count;
        benchmark.Start(engine, false);
        multithreaded_rendering = false;
      }
      ui.TextFormat("Benchmark: %s", benchmark.PhaseName());
      if (benchmark.IsRunning()) {
        ui.TextFormat("Phase progress: %u / %u", benchmark.PhaseFrame(),
                      benchmark.PhaseTargetFrames());
        ui.Text("Controls are locked; animation is disabled.");
      }
      if (benchmark.HasResult()) {
        const BenchmarkSamples &serial = benchmark.Serial();
        const BenchmarkSamples &parallel = benchmark.Parallel();
        const double serial_cpu = CpuFrameAverage(serial);
        const double parallel_cpu = CpuFrameAverage(parallel);
        ui.TextFormat("Comparable work: %s",
                      benchmark.IsComparable() ? "PASS" : "FAIL");
        ui.TextFormat("Single CPU: %.3f ms (%.1f FPS equivalent)",
                      serial_cpu, serial_cpu > 0.0 ? 1000.0 / serial_cpu : 0.0);
        ui.TextFormat("Multi CPU: %.3f ms (%.1f FPS equivalent)", parallel_cpu,
                      parallel_cpu > 0.0 ? 1000.0 / parallel_cpu : 0.0);
        ui.TextFormat("CPU frame speedup: %.3fx",
                      CpuFrameSpeedup(benchmark));
        ui.TextFormat("Visibility speedup: %.3fx",
                      VisibilityPrepareSpeedup(benchmark));
        ui.TextFormat("RenderFrame speedup: %.3fx",
                      RenderFrameSpeedup(benchmark));
        ui.TextFormat(
            "Visibility prepare: %.3f ms -> %.3f ms",
            serial.Average(serial.visibility_prepare_cpu_time_ms),
            parallel.Average(parallel.visibility_prepare_cpu_time_ms));
        ui.TextFormat(
            "Auto instancing: %.3f ms -> %.3f ms",
            serial.Average(serial.auto_instancing_cpu_time_ms),
            parallel.Average(parallel.auto_instancing_cpu_time_ms));
        ui.TextFormat(
            "Command prepare: %.3f ms -> %.3f ms",
            serial.Average(serial.command_prepare_cpu_time_ms),
            parallel.Average(parallel.command_prepare_cpu_time_ms));
        ui.TextFormat(
            "Parallel command record: %.3f ms (%0.1f secondary lists)",
            parallel.Average(parallel.command_record_cpu_time_ms),
            parallel.Average(parallel.secondary_command_buffer_count));
      }

      ui.Separator();
      const RenderThreadingStats stats = engine.GetRenderThreadingStats();
      const char *path = "Single-threaded";
      if (stats.active) {
        path = "Multithreaded";
      } else if (stats.requested_enabled && stats.fallback) {
        path = "Fallback";
      }
      ui.TextFormat("Path: %s", path);
      ui.TextFormat("Workers: %u", stats.worker_count);
      ui.TextFormat("Jobs: %u", stats.job_count);
      ui.TextFormat("  Visibility jobs: %u", stats.visibility_job_count);
      ui.TextFormat("  Command jobs: %u",
                    stats.command_recording_job_count);
      ui.TextFormat("Source draws: %zu", stats.source_draw_count);
      ui.TextFormat("Visible draws: %zu", stats.visible_draw_count);
      ui.TextFormat("Submitted draws: %zu", stats.submitted_draw_count);
      ui.TextFormat("Instanced batches: %zu", stats.instanced_batch_count);
      ui.TextFormat("Instanced objects: %zu", stats.instanced_instance_count);
      ui.TextFormat("Draw reduction: %zu", stats.draw_reduction_count);
      ui.TextFormat("Visibility prepare: %.3f ms",
                    stats.prepare_cpu_time_ms);
      ui.TextFormat("Main wait: %.3f ms", stats.worker_wait_time_ms);
      ui.TextFormat("Auto instancing: %.3f ms",
                    stats.auto_instancing_cpu_time_ms);
      ui.TextFormat("Command prepare: %.3f ms",
                    stats.command_prepare_cpu_time_ms);
      ui.TextFormat("Command record: %.3f ms",
                    stats.command_record_cpu_time_ms);
      ui.TextFormat("Command wait: %.3f ms",
                    stats.command_record_wait_time_ms);
      ui.TextFormat("Secondary lists: %zu",
                    stats.secondary_command_buffer_count);
      ui.TextFormat("Queue high-water: %zu", stats.queue_high_watermark);
      if (stats.fallback && !stats.fallback_reason.empty()) {
        ui.TextFormat("Fallback: %s", stats.fallback_reason.c_str());
      }
      if (const PerformanceStats *perf = engine.GetPerformanceStats()) {
        const PerformanceSnapshot &snapshot = perf->GetSnapshot();
        ui.TextFormat("FPS: %.1f", snapshot.fps);
        ui.TextFormat("CPU frame: %.3f ms", snapshot.cpu_frame_time_ms);
      }
    }
    ui.EndWindow();
  });

  float elapsed_time = 0.0f;
  scene->CreateUpdateScript(
      "multithreaded_rendering_controller",
      [&](SceneNode &, float real_delta_time) {
        runtime.Update(engine);
        benchmark.Update(engine);
        if (benchmark.IsRunning() || benchmark.HasResult()) {
          multithreaded_rendering =
              engine.IsMultithreadedRenderingEnabled();
        }
        const float delta_time = runtime.DeltaTime(real_delta_time);
        elapsed_time += delta_time;

        if (applied_object_count != active_object_count) {
          ApplyObjectVisibility(scene, objects, active_object_count);
          applied_object_count = active_object_count;
        }

        if (applied_frustum_culling != frustum_culling) {
          scene->SetFrustumCullingEnabled(frustum_culling);
          for (SceneNodeHandle object_handle : objects) {
            SceneNode *object = scene->GetNode(object_handle);
            if (object) {
              if (MeshRenderer *mesh_renderer =
                      object->GetComponent<MeshRenderer>()) {
                mesh_renderer->SetFrustumCullingEnabled(frustum_culling);
              }
            }
          }
          applied_frustum_culling = frustum_culling;
        }

        if (animate_objects) {
          const int count =
              std::min(active_object_count, static_cast<int>(objects.size()));
          for (int i = 0; i < count; ++i) {
            SceneNode *node = scene->GetNode(objects[static_cast<size_t>(i)]);
            if (!node) {
              continue;
            }
            const float spin = elapsed_time * (0.35f + 0.0015f * (i % 97));
            node->GetTransform().SetRotation(
                Vec3(0.15f * std::sin(spin), spin, 0.0f));
          }
        }

        const IKeyboardDevice *keyboard = input->GetKeyboard();
        if (keyboard->IsKeyDown(KeyCode::Escape)) {
          window->RequestClose();
        }

        const int width = window->GetFramebufferWidth();
        const int height = window->GetFramebufferHeight();
        if (height > 0) {
          camera.SetAspectRatio(static_cast<float>(std::max(1, width)) /
                                static_cast<float>(height));
        }
        scene->SetRenderView(camera);
      });

  engine.Run(application);

  renderer->WaitIdle();
  std::string report_error;
  if (!runtime.WritePerformanceReport(engine, &report_error)) {
    std::cerr << report_error << "\n";
    return -1;
  }
  if (benchmark.HasResult()) {
    std::cout << std::fixed << std::setprecision(3)
              << "Controlled A/B comparable: "
              << (benchmark.IsComparable() ? "PASS" : "FAIL") << "\n"
              << "Single-threaded CPU frame: "
              << CpuFrameAverage(benchmark.Serial()) << " ms\n"
              << "Multithreaded CPU frame: "
              << CpuFrameAverage(benchmark.Parallel()) << " ms\n"
              << "CPU frame speedup: " << CpuFrameSpeedup(benchmark)
              << "x\n"
              << "Visibility prepare speedup: "
              << VisibilityPrepareSpeedup(benchmark) << "x\n"
              << "RenderFrame speedup: " << RenderFrameSpeedup(benchmark)
              << "x\n";
  }
  if (!benchmark_report_path.empty() &&
      !WriteBenchmarkReport(benchmark_report_path, benchmark, &report_error)) {
    std::cerr << report_error << "\n";
    return -1;
  }
  if (run_cli_benchmark && !benchmark.IsComparable()) {
    std::cerr << "Controlled A/B benchmark did not execute comparable work\n";
    return -1;
  }
  return 0;
}
