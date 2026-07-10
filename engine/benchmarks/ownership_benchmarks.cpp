#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

#include <leisure/core/logger.h>
#include <leisure/core/material.h>
#include <leisure/core/resource_locator.h>
#include <leisure/core/resource_manager.h>
#include <leisure/render/frame_data.h>
#include <leisure/scene/scene.h>

namespace {

using Clock = std::chrono::steady_clock;

struct Options {
    uint64_t node_count = 4096;
    uint64_t scene_iterations = 200;
    uint64_t draw_iterations = 100;
    uint64_t cache_iterations = 250000;
    uint64_t warmup_iterations = 10;
};

struct BenchmarkResult {
    std::string_view name;
    uint64_t iterations = 0;
    uint64_t items_per_iteration = 0;
    double elapsed_ms = 0.0;
    double nanoseconds_per_item = 0.0;
    uint64_t checksum = 0;
};

void PrintUsage(const char* executable) {
    std::cout
        << "Usage: " << executable << " [options]\n"
        << "  --nodes N             Nodes in Scene benchmarks (default 4096)\n"
        << "  --scene-iterations N  Scene traversal samples (default 200)\n"
        << "  --draw-iterations N   Draw extraction samples (default 100)\n"
        << "  --cache-iterations N  Resource cache-hit samples (default 250000)\n"
        << "  --warmup N            Warmup samples per benchmark (default 10)\n";
}

bool ParsePositiveInteger(std::string_view text, uint64_t* value) {
    if (!value || text.empty()) {
        return false;
    }

    uint64_t parsed = 0;
    for (const char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
        const uint64_t digit = static_cast<uint64_t>(character - '0');
        if (parsed >
            (std::numeric_limits<uint64_t>::max() - digit) / 10u) {
            return false;
        }
        parsed = parsed * 10u + digit;
    }

    if (parsed == 0) {
        return false;
    }
    *value = parsed;
    return true;
}

bool ParseOptions(int argc, char* argv[], Options* options) {
    if (!options) {
        return false;
    }

    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (index + 1 >= argc) {
            std::cerr << "Missing value for " << argument << '\n';
            return false;
        }

        uint64_t* destination = nullptr;
        if (argument == "--nodes") {
            destination = &options->node_count;
        } else if (argument == "--scene-iterations") {
            destination = &options->scene_iterations;
        } else if (argument == "--draw-iterations") {
            destination = &options->draw_iterations;
        } else if (argument == "--cache-iterations") {
            destination = &options->cache_iterations;
        } else if (argument == "--warmup") {
            destination = &options->warmup_iterations;
        } else {
            std::cerr << "Unknown option: " << argument << '\n';
            return false;
        }

        if (!ParsePositiveInteger(argv[++index], destination)) {
            std::cerr << "Invalid positive integer for " << argument << '\n';
            return false;
        }
    }

    if (options->node_count > std::numeric_limits<uint32_t>::max()) {
        std::cerr << "--nodes exceeds the Scene handle index range\n";
        return false;
    }
    return true;
}

void PopulateScene(leisure::Scene* scene, uint64_t node_count,
                   bool renderable) {
    std::vector<leisure::SceneNodeHandle> nodes;
    nodes.reserve(static_cast<size_t>(node_count));

    constexpr uint64_t kBranchingFactor = 8;
    for (uint64_t index = 0; index < node_count; ++index) {
        const leisure::SceneNodeHandle handle = scene->CreateNode();
        leisure::SceneNode* node = scene->GetNode(handle);
        if (!node) {
            continue;
        }

        if (renderable) {
            node->SetMesh(1);
            node->SetMaterialHandle(1);
            leisure::MaterialParameters* material =
                node->GetMaterialOverrides();
            material->SetVector4(
                "baseColorFactor", leisure::Vec4(0.8f, 0.6f, 0.4f, 1.0f));
            material->SetFloat("roughnessFactor", 0.5f);
            material->SetFloat("metallicFactor", 0.1f);
        }

        if (index > 0) {
            const uint64_t parent_index = (index - 1) / kBranchingFactor;
            if (leisure::SceneNode* parent =
                    scene->GetNode(nodes[parent_index])) {
                parent->AddChild(node);
            }
        }
        nodes.push_back(handle);
    }
}

template <typename Function>
BenchmarkResult RunBenchmark(std::string_view name, uint64_t iterations,
                             uint64_t items_per_iteration,
                             uint64_t warmup_iterations,
                             Function&& function) {
    uint64_t checksum = 0;
    for (uint64_t index = 0; index < warmup_iterations; ++index) {
        checksum += function();
    }

    const auto begin = Clock::now();
    for (uint64_t index = 0; index < iterations; ++index) {
        checksum += function();
    }
    const auto end = Clock::now();

    const double elapsed_ns = static_cast<double>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin)
            .count());
    const double item_count =
        static_cast<double>(iterations) * items_per_iteration;
    return BenchmarkResult{
        .name = name,
        .iterations = iterations,
        .items_per_iteration = items_per_iteration,
        .elapsed_ms = elapsed_ns / 1.0e6,
        .nanoseconds_per_item = elapsed_ns / item_count,
        .checksum = checksum,
    };
}

void PrintResults(const Options& options,
                  const std::vector<BenchmarkResult>& results) {
    std::cout << "Leisure ownership benchmark\n"
              << "nodes=" << options.node_count
              << " warmup=" << options.warmup_iterations << "\n\n"
              << std::left << std::setw(30) << "benchmark"
              << std::right << std::setw(12) << "iterations"
              << std::setw(14) << "items/iter"
              << std::setw(14) << "total ms"
              << std::setw(16) << "ns/item"
              << std::setw(16) << "checksum" << '\n';

    for (const BenchmarkResult& result : results) {
        std::cout << std::left << std::setw(30) << result.name
                  << std::right << std::setw(12) << result.iterations
                  << std::setw(14) << result.items_per_iteration
                  << std::setw(14) << std::fixed << std::setprecision(3)
                  << result.elapsed_ms
                  << std::setw(16) << std::fixed << std::setprecision(2)
                  << result.nanoseconds_per_item
                  << std::setw(16) << result.checksum << '\n';
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--help" || argument == "-h") {
            PrintUsage(argv[0]);
            return 0;
        }
    }

    Options options;
    if (!ParseOptions(argc, argv, &options)) {
        return 2;
    }

    leisure::SetLogLevel(leisure::LogLevel::Off);

    leisure::Scene traversal_scene;
    PopulateScene(&traversal_scene, options.node_count, false);

    leisure::Scene render_scene;
    PopulateScene(&render_scene, options.node_count, true);
    leisure::RenderFrameData frame_data;

    leisure::ResourceLocator resource_locator;
    leisure::ResourceManager resources(nullptr, resource_locator);
    const leisure::MeshResourceHandle cube =
        resources.CreateProceduralMesh("cube");
    if (!cube.IsValid()) {
        std::cerr << "Failed to create the resource cache benchmark fixture\n";
        return 1;
    }

    std::vector<BenchmarkResult> results;
    results.reserve(3);
    results.push_back(RunBenchmark(
        "scene_update_traversal", options.scene_iterations,
        options.node_count, options.warmup_iterations,
        [&traversal_scene, &options]() {
            traversal_scene.Update(1.0f / 60.0f);
            return options.node_count;
        }));
    results.push_back(RunBenchmark(
        "material_draw_extraction", options.draw_iterations,
        options.node_count, options.warmup_iterations,
        [&render_scene, &frame_data]() {
            render_scene.BuildRenderFrameData(&frame_data);
            return static_cast<uint64_t>(frame_data.draws.size());
        }));
    results.push_back(RunBenchmark(
        "resource_cache_load_hit", options.cache_iterations, 1,
        options.warmup_iterations,
        [&resources]() {
            const leisure::MeshResourceHandle handle =
                resources.CreateProceduralMesh("cube");
            return static_cast<uint64_t>(handle.id.index) +
                   static_cast<uint64_t>(handle.id.generation);
        }));

    PrintResults(options, results);
    return 0;
}
