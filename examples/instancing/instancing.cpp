#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <vector>

using namespace leisure;

int main(int argc, char* argv[]) {
    EngineConfig config;
    config.window_title = "Leisure Engine - Instanced Rendering";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    auto* renderer = engine.GetRenderer();
    auto* scene = engine.GetScene();
    ResourceManager resource_manager(engine.GetDevice());

    const ShaderHandle vertex_shader = renderer->LoadShader(
        examples::ShaderPath(argv[0], "instanced_color.vert.slang"), "main");
    const ShaderHandle fragment_shader = renderer->LoadShader(
        examples::ShaderPath(argv[0], "instanced_color.frag.slang"), "main");
    const PipelineHandle pipeline =
        renderer->CreateGraphicsPipeline(vertex_shader, fragment_shader);

    auto cube = resource_manager.CreateProceduralMesh("cube");
    if (!cube || pipeline == INVALID_PIPELINE) {
        return -1;
    }
    const MeshHandle mesh = renderer->CreateMesh(cube->ToMeshData());
    if (mesh == INVALID_MESH) {
        return -1;
    }

    constexpr int kRows = 20;
    constexpr int kColumns = 20;
    std::vector<InstanceData> instances(kRows * kColumns);
    auto update_instances = [&](float time) {
        for (int row = 0; row < kRows; ++row) {
            for (int column = 0; column < kColumns; ++column) {
                const size_t index =
                    static_cast<size_t>(row * kColumns + column);
                const float x = (column - (kColumns - 1) * 0.5f) * 1.15f;
                const float z = (row - (kRows - 1) * 0.5f) * 1.15f;
                const float wave =
                    std::sin(time * 2.0f + x * 0.35f + z * 0.3f);
                glm::mat4 transform =
                    glm::translate(glm::mat4(1.0f),
                                   glm::vec3(x, wave * 0.8f, z));
                transform = glm::rotate(
                    transform, time * 0.4f + wave * 0.25f,
                    glm::normalize(glm::vec3(0.3f, 1.0f, 0.2f)));
                transform = glm::scale(transform, glm::vec3(0.42f));
                instances[index].transform = transform;
                instances[index].color = glm::vec4(
                    0.35f + 0.55f *
                        static_cast<float>(column) / (kColumns - 1),
                    0.3f + 0.6f *
                        static_cast<float>(row) / (kRows - 1),
                    0.65f + wave * 0.2f, 1.0f);
            }
        }
    };

    update_instances(0.0f);
    std::vector<InstanceBufferHandle> instance_buffers(
        engine.GetFramesInFlight(), INVALID_INSTANCE_BUFFER);
    for (InstanceBufferHandle& buffer : instance_buffers) {
        buffer = renderer->CreateInstanceBuffer(instances);
        if (buffer == INVALID_INSTANCE_BUFFER) {
            return -1;
        }
    }

    auto node = scene->CreateNode("InstancedCubes");
    node->SetMesh(mesh);
    node->SetPipeline(pipeline);
    node->SetInstanceBuffer(
        instance_buffers.front(), static_cast<uint32_t>(instances.size()));
    MaterialParameters material;
    material.SetVector4("baseColor", glm::vec4(1.0f));
    node->SetMaterial(material);

    Camera::Config camera_config;
    camera_config.position = glm::vec3(17.0f, 15.0f, 20.0f);
    camera_config.near_plane = 0.1f;
    camera_config.far_plane = 150.0f;
    Camera camera(camera_config);
    camera.LookAt(glm::vec3(0.0f));

    float elapsed_time = 0.0f;
    engine.SetRenderCallback([&](float delta_time) {
        elapsed_time += delta_time;
        update_instances(elapsed_time);
        const uint32_t frame_index = engine.GetCurrentFrameIndex();
        const InstanceBufferHandle instance_buffer =
            instance_buffers[frame_index];
        renderer->UpdateInstanceBuffer(instance_buffer, instances);
        node->SetInstanceBuffer(
            instance_buffer, static_cast<uint32_t>(instances.size()));

        const int width = engine.GetWindow()->GetWidth();
        const int height = engine.GetWindow()->GetHeight();
        if (height > 0) {
            camera.SetAspectRatio(
                static_cast<float>(width) / static_cast<float>(height));
        }
        scene->SetRenderView(camera.CreateRenderView());
    });

    engine.Run();

    renderer->WaitIdle();
    for (const InstanceBufferHandle buffer : instance_buffers) {
        renderer->DestroyInstanceBuffer(buffer);
    }
    renderer->DestroyMesh(mesh);
    renderer->DestroyPipeline(pipeline);
    renderer->DestroyShader(fragment_shader);
    renderer->DestroyShader(vertex_shader);
    return 0;
}
