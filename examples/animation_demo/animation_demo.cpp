
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <leisure/math/math.h>
#include <leisure/animation/animation.h>
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>
#include <leisure/core/logger.h>

using namespace leisure;

namespace {

Material BuildPBRMaterial(
    const Material* source,
    const std::unordered_map<std::string, TextureHandle>& textures) {
    Material material;
    if (source) {
        material = *source;
    } else {
        material.SetVector4("baseColorFactor",
                            Vec4(0.8f, 0.5f, 0.2f, 1.0f));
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
    return material;
}

Material BuildBlinnPhongMaterial(TextureHandle albedo) {
    Material material;
    if (albedo != INVALID_TEXTURE) {
        material.SetTexture("gTexture", albedo);
        material.SetInt("useTexture", 1);
    } else {
        material.SetInt("useTexture", 0);
    }
    material.SetVector3("lightDir",
                        Normalize(Vec3(1.0f, 2.0f, 1.5f)));
    material.SetVector3("lightColor", Vec3(1.0f, 0.96f, 0.9f));
    material.SetVector3("ambientColor", Vec3(0.16f, 0.18f, 0.24f));
    material.SetFloat("shininess", 48.0f);
    return material;
}

TextureHandle FindAlbedoTexture(
    const Material* material,
    const std::unordered_map<std::string, TextureHandle>& textures) {
    if (!material) {
        return INVALID_TEXTURE;
    }
    const std::string& path = material->GetTexturePath("gAlbedoMap");
    auto found = textures.find(path);
    return found == textures.end() ? INVALID_TEXTURE : found->second;
}

struct AnimatedSubmesh {
    uint32_t slot = 0;
    MaterialHandle pbr_material = INVALID_MATERIAL;
    MaterialHandle blinn_phong_material = INVALID_MATERIAL;
};

struct SkinnedInstance {
    uint32_t node_index = 0;
    uint32_t skin_index = 0;
    SceneNodeHandle node;
    std::vector<AnimatedSubmesh> submeshes;
    std::unique_ptr<GPUSkinningPalette> palette;
    std::vector<Mat4> joint_matrices;
};

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    LOG_INFO("=== Animation Demo ===");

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
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* renderer = engine.GetRenderer();
    auto* resources = engine.GetResourceManager();
    auto* assets = engine.GetRenderAssets();
    auto* scene = engine.GetScene();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();

    const std::string fox_path =
        "game://animation_demo/Fox.glb";
    const GLTFModelResourceHandle fox_handle = resources->LoadGLTF(fox_path);
    const GLTFModel* fox = resources->GetGLTFModel(fox_handle);
    if (!fox || !fox->IsLoaded() || fox->GetSkins().empty() ||
        fox->GetAnimations().empty()) {
        LOG_ERROR("Failed to load animated Fox glTF: {}", fox_path);
        return -1;
    }

    std::unordered_map<std::string, TextureHandle> texture_handles;
    for (TextureResourceHandle texture_resource : fox->GetTextures()) {
        const Texture* texture = resources->GetTexture(texture_resource);
        if (!texture || !texture->IsLoaded()) {
            continue;
        }
        const TextureHandle handle =
            assets->RegisterTexture(texture_resource, texture->GetPath());
        if (handle != INVALID_TEXTURE) {
            texture_handles[texture->GetPath()] = handle;
        }
    }

    const std::string checkerboard_path = "game://primitives/checkerboard.png";
    const TextureHandle checkerboard_handle =
        assets->LoadTexture(checkerboard_path);
    if (checkerboard_handle == INVALID_TEXTURE) {
        LOG_ERROR("Failed to load checkerboard texture");
        return -1;
    }

    auto pbr_pipeline =
        assets->LoadShader("engine://shaders/pbr.leshader");
    auto blinn_pipeline =
        assets->LoadShader("engine://shaders/blinn_phong.leshader");
    if (pbr_pipeline == INVALID_SHADER ||
        blinn_pipeline == INVALID_SHADER) {
        LOG_ERROR("Failed to create animation demo pipelines");
        return -1;
    }

    auto* ambient_light =
        scene->CreateLightForSetup(
            "ambient_light", LightComponentType::Ambient);
    ambient_light->SetColor(Vec3(0.16f, 0.18f, 0.24f));

    auto* key_light =
        scene->CreateLightForSetup(
            "key_light", LightComponentType::Directional);
    key_light->SetDirection(Vec3(1.0f, 2.0f, 1.5f));
    key_light->SetColor(Vec3(1.0f, 0.96f, 0.9f));
    key_light->SetIntensity(2.5f);

    // CPU property animation: a procedural cube animates position, scale, and
    // a material property through callback-backed keyframe tracks.
    const MeshHandle cube_mesh_handle =
        assets->CreateProceduralMesh("cube");
    if (cube_mesh_handle == INVALID_MESH) {
        LOG_ERROR("Failed to create animation demo cube mesh");
        return -1;
    }
    auto property_node = scene->CreateNodeForSetup("CPU property animation");
    property_node->SetMesh(cube_mesh_handle);
    Material property_material = BuildBlinnPhongMaterial(checkerboard_handle);
    property_material.SetShader(blinn_pipeline);
    property_node->SetMaterialHandle(
        assets->CreateMaterialHandle(property_material));

    PropertyAnimator property_animator;
    property_animator.AddTrack<Vec3>(
        {{0.0f, Vec3(-2.2f, 0.4f, 0.0f)},
         {1.0f, Vec3(-2.2f, 1.4f, 0.0f)},
         {2.0f, Vec3(-2.2f, 0.4f, 0.0f)}},
        [property_node](const Vec3& position) {
            property_node->GetTransform().SetPosition(position);
        });
    property_animator.AddTrack<Vec3>(
        {{0.0f, Vec3(0.55f)},
         {1.0f, Vec3(0.85f)},
         {2.0f, Vec3(0.55f)}},
        [property_node](const Vec3& scale) {
            property_node->GetTransform().SetScale(scale);
        });
    property_animator.AddTrack<float>(
        {{0.0f, 12.0f}, {1.0f, 96.0f}, {2.0f, 12.0f}},
        [property_node](const float& shininess) {
            if (MaterialParameters* material =
                    property_node->GetMaterialOverrides()) {
                material->SetFloat("shininess", shininess);
            }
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
            LOG_ERROR("Failed to create GPU skinning palette");
            return -1;
        }

        const auto& mesh = fox->GetMeshes()[instance.mesh_index];
        const MeshHandle mesh_handle =
            assets->UploadMeshWithSubmeshes(
                mesh,
                "animation:" + fox_path + ":" +
                    std::to_string(instance.mesh_index) + ":all");
        if (mesh_handle == INVALID_MESH) {
            LOG_ERROR("Failed to upload skinned mesh {}",
                      instance.mesh_index);
            return -1;
        }

        SceneNode* skinned_node = scene->CreateNodeForSetup(instance.name);
        skinned_instance.node = skinned_node->GetHandle();
        MeshRenderer* skinned_renderer =
            skinned_node->AddComponent<MeshRenderer>();
        skinned_renderer->SetMesh(mesh_handle);
        skinned_renderer->SetSubmeshCount(mesh.GetSubMeshCount());

        for (uint32_t submesh_index = 0;
             submesh_index < mesh.GetSubMeshCount(); ++submesh_index) {
            const auto& submesh = mesh.GetSubMeshes()[submesh_index];

            const Material* source_material = nullptr;
            if (submesh.material_index >= 0 &&
                submesh.material_index <
                    static_cast<int32_t>(fox->GetMaterials().size())) {
                source_material =
                    &fox->GetMaterials()[submesh.material_index];
            }
            AnimatedSubmesh animated_submesh;
            animated_submesh.slot = submesh_index;
            Material pbr_material =
                BuildPBRMaterial(source_material, texture_handles);
            pbr_material.SetShader(pbr_pipeline);
            animated_submesh.pbr_material =
                assets->CreateMaterialHandle(pbr_material);
            Material blinn_phong_material = BuildBlinnPhongMaterial(
                FindAlbedoTexture(source_material, texture_handles));
            blinn_phong_material.SetShader(blinn_pipeline);
            animated_submesh.blinn_phong_material =
                assets->CreateMaterialHandle(blinn_phong_material);
            skinned_renderer->SetSubmeshIndex(
                submesh_index, submesh_index);
            skinned_renderer->SetSubmeshMaterialHandle(
                submesh_index,
                start_with_blinn_phong ?
                    animated_submesh.blinn_phong_material :
                    animated_submesh.pbr_material);
            skinned_instance.submeshes.push_back(
                std::move(animated_submesh));
        }
        skinned_instances.push_back(std::move(skinned_instance));
    }

    if (skinned_instances.empty()) {
        LOG_ERROR("Fox model did not produce a skinned mesh instance");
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

    engine.SetToolUICallback([&](ToolUI& ui) {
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

    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
            return;
        }

        property_animator.SetSpeed(property_speed);
        property_animator.SetPlaying(property_animation_enabled);
        property_animator.Update(delta_time);

        skeletal_animator.SetSpeed(skeletal_speed);
        skeletal_animator.SetPlaying(skeletal_animation_enabled);
        skeletal_animator.Update(delta_time);

        const int width = std::max(1, window->GetFramebufferWidth());
        const int height = std::max(1, window->GetFramebufferHeight());
        const float aspect =
            static_cast<float>(width) / static_cast<float>(height);
        const Vec3 target(0.0f, 0.8f, 0.0f);
        const Vec3 camera_position =
            target + Vec3(std::sin(camera_azimuth) * 6.0f, 2.7f,
                               std::cos(camera_azimuth) * 6.0f);
        const Mat4 view = LookAt(
            camera_position, target, Vec3(0.0f, 1.0f, 0.0f));
        const Mat4 projection = Perspective(
            Radians(55.0f), aspect, 0.05f, 100.0f);
        scene->SetRenderView(
            projection * view, camera_position, skeletal_animator.GetTime());
        if (MaterialParameters* material =
                property_node->GetMaterialOverrides()) {
            material->SetVector3("cameraPos", camera_position);
        }

        const uint32_t frame_index = engine.GetCurrentFrameIndex();
        const Mat4 fox_presentation =
            Translate(Mat4(1.0f), Vec3(1.25f, 0.0f, 0.0f)) *
            Scale(Mat4(1.0f), Vec3(0.02f));
        for (auto& instance : skinned_instances) {
            SceneNode* skinned_node = scene->GetNode(instance.node);
            MeshRenderer* skinned_renderer =
                skinned_node ? skinned_node->GetComponent<MeshRenderer>() :
                               nullptr;
            skeletal_animator.BuildSkinMatrices(
                instance.skin_index, instance.node_index,
                &instance.joint_matrices);
            instance.palette->Update(frame_index,
                                     instance.joint_matrices);

            const Mat4 model_matrix =
                fox_presentation *
                skeletal_animator.GetNodeWorldTransform(
                    instance.node_index);
            if (skinned_node) {
                skinned_node->GetTransform().SetLocalMatrix(model_matrix);
            }
            for (auto& submesh : instance.submeshes) {
                if (skinned_renderer) {
                    skinned_renderer->SetSubmeshMaterialHandle(
                        submesh.slot,
                        material_mode == 0 ? submesh.pbr_material
                                           : submesh.blinn_phong_material);
                    instance.palette->Bind(
                        skinned_renderer->GetSubmeshMaterialOverrides(
                            submesh.slot),
                        frame_index);
                }
            }
        }
    });

    engine.Run();
    renderer->WaitIdle();

    for (auto& instance : skinned_instances) {
        instance.palette->Cleanup();
    }
    scene->Clear();

    return 0;
}
