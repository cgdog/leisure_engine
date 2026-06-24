#include "../example_paths.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <leisure/animation/animation.h>
#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/core/window.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/game_ui.h>
#include <spdlog/spdlog.h>

using namespace leisure;

namespace {

MaterialParameters BuildPBRMaterial(
    const std::shared_ptr<Material>& source,
    const std::unordered_map<std::string, TextureHandle>& textures) {
    MaterialParameters material;
    if (source) {
        material = source->GetParameters();
    } else {
        material.SetVector4("baseColorFactor",
                            glm::vec4(0.8f, 0.5f, 0.2f, 1.0f));
        material.SetFloat("metallicFactor", 0.0f);
        material.SetFloat("roughnessFactor", 0.7f);
        material.SetFloat("occlusionStrength", 1.0f);
        material.SetFloat("emissiveStrength", 0.0f);
    }

    struct TextureFlag {
        const char* texture_name;
        const char* flag_name;
    };
    constexpr TextureFlag kTextureFlags[] = {
        {"gAlbedoMap", "useAlbedoTexture"},
        {"gNormalMap", "useNormalTexture"},
        {"gMetallicRoughnessMap", "useMetallicRoughnessTexture"},
        {"gOcclusionMap", "useOcclusionTexture"},
        {"gEmissiveMap", "useEmissiveTexture"},
    };
    for (const auto& flag : kTextureFlags) {
        material.SetInt(flag.flag_name, 0);
        if (!source) {
            continue;
        }
        const std::string& path = source->GetTexturePath(flag.texture_name);
        auto texture = textures.find(path);
        if (!path.empty() && texture != textures.end()) {
            material.SetTexture(flag.texture_name, texture->second);
            material.SetInt(flag.flag_name, 1);
        }
    }
    material.SetInt("useIBL", 0);
    material.SetFloat("iblIntensity", 1.0f);
    return material;
}

MaterialParameters BuildBlinnPhongMaterial(TextureHandle albedo) {
    MaterialParameters material;
    if (albedo != INVALID_TEXTURE) {
        material.SetTexture("gTexture", albedo);
        material.SetInt("useTexture", 1);
    } else {
        material.SetInt("useTexture", 0);
    }
    material.SetVector3("lightDir",
                        glm::normalize(glm::vec3(1.0f, 2.0f, 1.5f)));
    material.SetVector3("lightColor", glm::vec3(1.0f, 0.96f, 0.9f));
    material.SetVector3("ambientColor", glm::vec3(0.16f, 0.18f, 0.24f));
    material.SetFloat("shininess", 48.0f);
    return material;
}

TextureHandle FindAlbedoTexture(
    const std::shared_ptr<Material>& material,
    const std::unordered_map<std::string, TextureHandle>& textures) {
    if (!material) {
        return INVALID_TEXTURE;
    }
    const std::string& path = material->GetTexturePath("gAlbedoMap");
    auto found = textures.find(path);
    return found == textures.end() ? INVALID_TEXTURE : found->second;
}

struct AnimatedSubmesh {
    std::shared_ptr<SceneNode> node;
    MaterialParameters pbr_material;
    MaterialParameters blinn_phong_material;
};

struct SkinnedInstance {
    uint32_t node_index = 0;
    uint32_t skin_index = 0;
    std::vector<AnimatedSubmesh> submeshes;
    std::unique_ptr<GPUSkinningPalette> palette;
    std::vector<glm::mat4> joint_matrices;
};

}  // namespace

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("=== Animation Demo ===");

    bool start_with_blinn_phong = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--blinn") {
            start_with_blinn_phong = true;
        }
    }

    EngineConfig config;
    config.window_title = "Leisure Engine - CPU Animation + GPU Skinning";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_game_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        SPDLOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* renderer = engine.GetRenderer();
    auto* scene = engine.GetScene();
    auto* window = engine.GetWindow();
    ResourceManager resource_manager(engine.GetDevice());

    const std::string fox_path =
        leisure::examples::AssetPath(argv[0], "animation_demo", "Fox.glb");
    auto fox = resource_manager.LoadGLTF(fox_path);
    if (!fox || !fox->IsLoaded() || fox->GetSkins().empty() ||
        fox->GetAnimations().empty()) {
        SPDLOG_ERROR("Failed to load animated Fox glTF: {}", fox_path);
        return -1;
    }

    std::vector<TextureHandle> texture_handles_to_destroy;
    std::unordered_map<std::string, TextureHandle> texture_handles;
    for (const auto& texture : fox->GetTextures()) {
        const TextureHandle handle = renderer->RegisterTexture(
            texture->GetRHITexture(), texture->GetRHISampler());
        if (handle != INVALID_TEXTURE) {
            texture_handles[texture->GetPath()] = handle;
            texture_handles_to_destroy.push_back(handle);
        }
    }

    const std::string checkerboard_path = leisure::examples::AssetPath(
        argv[0], "primitives", "checkerboard.png");
    auto checkerboard = resource_manager.LoadTexture(checkerboard_path);
    if (!checkerboard || !checkerboard->IsLoaded()) {
        SPDLOG_ERROR("Failed to load checkerboard texture");
        return -1;
    }
    const TextureHandle checkerboard_handle = renderer->RegisterTexture(
        checkerboard->GetRHITexture(), checkerboard->GetRHISampler());
    texture_handles_to_destroy.push_back(checkerboard_handle);

    const ShaderHandle pbr_vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang"), "main");
    const ShaderHandle pbr_fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "pbr.frag.slang"), "main");
    const ShaderHandle blinn_vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "blinn_phong.vert.slang"),
        "main");
    const ShaderHandle blinn_fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "blinn_phong.frag.slang"),
        "main");
    if (pbr_vertex == INVALID_SHADER || pbr_fragment == INVALID_SHADER ||
        blinn_vertex == INVALID_SHADER ||
        blinn_fragment == INVALID_SHADER) {
        SPDLOG_ERROR("Failed to load animation demo shaders");
        return -1;
    }

    const PipelineHandle pbr_pipeline =
        renderer->CreateGraphicsPipeline(pbr_vertex, pbr_fragment);
    const PipelineHandle blinn_pipeline =
        renderer->CreateGraphicsPipeline(blinn_vertex, blinn_fragment);
    if (pbr_pipeline == INVALID_PIPELINE ||
        blinn_pipeline == INVALID_PIPELINE) {
        SPDLOG_ERROR("Failed to create animation demo pipelines");
        return -1;
    }

    AmbientLight ambient;
    ambient.color = glm::vec3(0.16f, 0.18f, 0.24f);
    scene->SetAmbientLight(ambient);
    DirectionalLight light;
    light.direction = glm::normalize(glm::vec3(1.0f, 2.0f, 1.5f));
    light.color = glm::vec3(1.0f, 0.96f, 0.9f);
    light.intensity = 2.5f;
    scene->AddDirectionalLight(light);

    std::vector<MeshHandle> mesh_handles;

    // CPU property animation: a procedural cube animates position, scale, and
    // a material property through callback-backed keyframe tracks.
    auto cube_mesh = resource_manager.CreateProceduralMesh("cube");
    const MeshHandle cube_mesh_handle =
        renderer->CreateMesh(cube_mesh->ToMeshData());
    mesh_handles.push_back(cube_mesh_handle);
    auto property_node = scene->CreateNode("CPU property animation");
    property_node->SetMesh(cube_mesh_handle);
    property_node->SetPipeline(blinn_pipeline);
    property_node->SetMaterial(
        BuildBlinnPhongMaterial(checkerboard_handle));

    PropertyAnimator property_animator;
    property_animator.AddTrack<glm::vec3>(
        {{0.0f, glm::vec3(-2.2f, 0.4f, 0.0f)},
         {1.0f, glm::vec3(-2.2f, 1.4f, 0.0f)},
         {2.0f, glm::vec3(-2.2f, 0.4f, 0.0f)}},
        [property_node](const glm::vec3& position) {
            property_node->GetTransform().SetPosition(position);
        });
    property_animator.AddTrack<glm::vec3>(
        {{0.0f, glm::vec3(0.55f)},
         {1.0f, glm::vec3(0.85f)},
         {2.0f, glm::vec3(0.55f)}},
        [property_node](const glm::vec3& scale) {
            property_node->GetTransform().SetScale(scale);
        });
    property_animator.AddTrack<float>(
        {{0.0f, 12.0f}, {1.0f, 96.0f}, {2.0f, 12.0f}},
        [property_node](const float& shininess) {
            property_node->GetMaterial().SetFloat("shininess", shininess);
        });
    property_animator.Play();

    SkeletalAnimator skeletal_animator(fox);
    skeletal_animator.SetAnimation(1);

    std::vector<SkinnedInstance> skinned_instances;
    for (const auto& instance : fox->GetMeshInstances()) {
        if (instance.skin_index < 0 ||
            instance.skin_index >= static_cast<int32_t>(fox->GetSkins().size()) ||
            instance.mesh_index >= fox->GetMeshes().size()) {
            continue;
        }

        SkinnedInstance skinned_instance;
        skinned_instance.node_index = instance.node_index;
        skinned_instance.skin_index =
            static_cast<uint32_t>(instance.skin_index);
        skinned_instance.palette = std::make_unique<GPUSkinningPalette>();
        const uint32_t joint_count = static_cast<uint32_t>(
            fox->GetSkins()[skinned_instance.skin_index].joints.size());
        if (!skinned_instance.palette->Initialize(
                renderer, engine.GetFramesInFlight(), joint_count)) {
            SPDLOG_ERROR("Failed to create GPU skinning palette");
            return -1;
        }

        const auto& mesh = fox->GetMeshes()[instance.mesh_index];
        for (uint32_t submesh_index = 0;
             submesh_index < mesh->GetSubMeshCount(); ++submesh_index) {
            const auto& submesh = mesh->GetSubMeshes()[submesh_index];
            const MeshHandle mesh_handle =
                renderer->CreateMesh(mesh->ToMeshData(submesh_index));
            mesh_handles.push_back(mesh_handle);

            auto node = scene->CreateNode(
                instance.name + "/" + submesh.name);
            node->SetMesh(mesh_handle);
            node->SetPipeline(pbr_pipeline);

            std::shared_ptr<Material> source_material;
            if (submesh.material_index >= 0 &&
                submesh.material_index <
                    static_cast<int32_t>(fox->GetMaterials().size())) {
                source_material =
                    fox->GetMaterials()[submesh.material_index];
            }
            AnimatedSubmesh animated_submesh;
            animated_submesh.node = std::move(node);
            animated_submesh.pbr_material =
                BuildPBRMaterial(source_material, texture_handles);
            animated_submesh.blinn_phong_material =
                BuildBlinnPhongMaterial(
                    FindAlbedoTexture(source_material, texture_handles));
            skinned_instance.submeshes.push_back(
                std::move(animated_submesh));
        }
        skinned_instances.push_back(std::move(skinned_instance));
    }

    if (skinned_instances.empty()) {
        SPDLOG_ERROR("Fox model did not produce a skinned mesh instance");
        return -1;
    }

    bool property_animation_enabled = true;
    bool skeletal_animation_enabled = true;
    float property_speed = 1.0f;
    float skeletal_speed = 1.0f;
    int animation_index = 1;
    int material_mode = start_with_blinn_phong ? 1 : 0;
    float camera_azimuth = 0.0f;

    std::vector<std::string_view> animation_names;
    animation_names.reserve(fox->GetAnimations().size());
    for (const auto& animation : fox->GetAnimations()) {
        animation_names.push_back(animation.name);
    }
    const std::array<std::string_view, 2> material_names = {
        "PBR", "Blinn-Phong"};

    engine.SetUICallback([&](GameUI& ui) {
        ui.SetNextWindowSize(360.0f, 0.0f);
        if (ui.BeginWindow("Animation")) {
            ui.Text("CPU property animation");
            ui.Checkbox("Enable property animation",
                        &property_animation_enabled);
            ui.SliderFloat("Property speed", &property_speed, 0.0f, 3.0f);
            float property_time = property_animator.GetTime();
            if (ui.SliderFloat("Property time", &property_time, 0.0f,
                               property_animator.GetDuration())) {
                property_animator.Seek(property_time);
            }

            ui.Separator();
            ui.Text("GPU skinning animation");
            ui.Checkbox("Enable skeletal animation",
                        &skeletal_animation_enabled);
            ui.SliderFloat("Skeletal speed", &skeletal_speed, 0.0f, 3.0f);

            if (ui.Combo("Clip", &animation_index, animation_names)) {
                skeletal_animator.SetAnimation(
                    static_cast<uint32_t>(animation_index));
            }
            ui.Combo("Skinned material", &material_mode, material_names);

            float skeletal_time = skeletal_animator.GetTime();
            if (ui.SliderFloat("Skeletal time", &skeletal_time, 0.0f,
                               skeletal_animator.GetDuration())) {
                skeletal_animator.Seek(skeletal_time);
            }
            if (ui.Button("Reset animations")) {
                property_animator.Seek(0.0f);
                skeletal_animator.Seek(0.0f);
            }

            ui.Separator();
            ui.SliderAngle("Camera azimuth", &camera_azimuth, -180.0f,
                           180.0f);
            ui.TextFormat("Joints: %zu", fox->GetSkins()[0].joints.size());
            ui.TextFormat(
                "GPU palette buffers: %u/frame",
                static_cast<uint32_t>(skinned_instances.size()));
        }
        ui.EndWindow();
    });

    GLFWwindow* glfw_window =
        static_cast<GLFWwindow*>(window->GetNativeWindow());
    engine.SetRenderCallback([&](float delta_time) {
        if (glfwGetKey(glfw_window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(glfw_window, GLFW_TRUE);
            return;
        }

        property_animator.SetSpeed(property_speed);
        property_animator.SetPlaying(property_animation_enabled);
        property_animator.Update(delta_time);

        skeletal_animator.SetSpeed(skeletal_speed);
        skeletal_animator.SetPlaying(skeletal_animation_enabled);
        skeletal_animator.Update(delta_time);

        int width = 1;
        int height = 1;
        glfwGetFramebufferSize(glfw_window, &width, &height);
        const float aspect =
            static_cast<float>(width) / static_cast<float>(height);
        const glm::vec3 target(0.0f, 0.8f, 0.0f);
        const glm::vec3 camera_position =
            target + glm::vec3(std::sin(camera_azimuth) * 6.0f, 2.7f,
                               std::cos(camera_azimuth) * 6.0f);
        const glm::mat4 view = glm::lookAt(
            camera_position, target, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 projection = glm::perspective(
            glm::radians(55.0f), aspect, 0.05f, 100.0f);
        FrameParams frame;
        frame.view_proj = projection * view;
        frame.camera_pos = camera_position;
        scene->SetFrameParams(frame);
        property_node->SetFrameParams(frame);
        property_node->GetMaterial().SetVector3("cameraPos",
                                                 camera_position);

        const uint32_t frame_index = engine.GetCurrentFrameIndex();
        const glm::mat4 fox_presentation =
            glm::translate(glm::mat4(1.0f), glm::vec3(1.25f, 0.0f, 0.0f)) *
            glm::scale(glm::mat4(1.0f), glm::vec3(0.02f));
        for (auto& instance : skinned_instances) {
            skeletal_animator.BuildSkinMatrices(
                instance.skin_index, instance.node_index,
                &instance.joint_matrices);
            instance.palette->Update(frame_index,
                                     instance.joint_matrices);

            const glm::mat4 model_matrix =
                fox_presentation *
                skeletal_animator.GetNodeWorldTransform(
                    instance.node_index);
            for (auto& submesh : instance.submeshes) {
                MaterialParameters material =
                    material_mode == 0 ? submesh.pbr_material
                                       : submesh.blinn_phong_material;
                instance.palette->Bind(&material, frame_index);
                material.SetMatrix4("modelMatrix", model_matrix);
                material.SetVector3("cameraPos", camera_position);
                submesh.node->SetPipeline(
                    material_mode == 0 ? pbr_pipeline : blinn_pipeline);
                submesh.node->SetMaterial(material);
                submesh.node->SetFrameParams(frame);
            }
        }
    });

    engine.Run();
    renderer->WaitIdle();

    for (auto& instance : skinned_instances) {
        instance.palette->Cleanup();
    }
    scene->Clear();
    for (MeshHandle mesh : mesh_handles) {
        renderer->DestroyMesh(mesh);
    }
    renderer->DestroyPipeline(pbr_pipeline);
    renderer->DestroyPipeline(blinn_pipeline);
    renderer->DestroyShader(pbr_vertex);
    renderer->DestroyShader(pbr_fragment);
    renderer->DestroyShader(blinn_vertex);
    renderer->DestroyShader(blinn_fragment);
    for (TextureHandle texture : texture_handles_to_destroy) {
        if (texture != INVALID_TEXTURE) {
            renderer->DestroyTexture(texture);
        }
    }

    return 0;
}
