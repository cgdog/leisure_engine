#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/window.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/scene.h>
#include <leisure/scene/node.h>
#include <leisure/core/logger.h>
#include <algorithm>
#include <cmath>
#include <leisure/math/math.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace leisure;

/**
 * @brief glTF PBR Demo - Renders DamagedHelmet with PBR lighting.
 *
 * Features:
 * - glTF model loading (DamagedHelmet.glb)
 * - PBR material system (metallic-roughness)
 * - Directional light with ambient
 * - Orbit camera with mouse interaction
 * - Auto-rotation toggle
 * - HDR/EXR environment map with IBL (irradiance, prefiltered specular, BRDF LUT)
 * - Optional skybox rendering for the loaded environment
 *
 * Controls:
 * - Left mouse drag: Orbit camera
 * - Scroll: Zoom in/out
 * - Space: Toggle auto-rotation
 * - B: Toggle skybox when available
 * - +/- : Zoom in/out
 * - ESC: Exit
 */

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    LOG_INFO("=== glTF PBR Demo - DamagedHelmet ===");

    std::string model_path = leisure::examples::AssetPath(
        argv[0], "gltf_demo", "DamagedHelmet.glb");
    const std::string hdr_env_path = leisure::examples::AssetPath(
        argv[0], "gltf_demo", "environment.hdr");
    const std::string exr_env_path = leisure::examples::AssetPath(
        argv[0], "gltf_demo", "quarry_01_1k.exr");
    std::string env_path = hdr_env_path;
    bool render_skybox = true;
    bool auto_rotate = true;

    std::vector<std::string> positional_args;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--no-skybox") {
            render_skybox = false;
        } else if (arg == "--no-auto-rotate") {
            auto_rotate = false;
        } else if (arg == "--exr-env") {
            env_path = exr_env_path;
        } else if (arg == "--env" && i + 1 < argc) {
            env_path = argv[++i];
        } else {
            positional_args.push_back(arg);
        }
    }
    if (!positional_args.empty()) model_path = positional_args[0];
    if (positional_args.size() > 1) env_path = positional_args[1];

    LOG_INFO("Model path: {}", model_path);
    LOG_INFO("Env map path: {}", env_path);
    LOG_INFO("Skybox: {}", render_skybox ? "enabled" : "disabled");

    EngineConfig config;
    config.window_title = "Leisure Engine - glTF PBR Demo (DamagedHelmet)";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* resources = engine.GetResourceManager();
    auto* assets = engine.GetRenderAssets();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();

    // ========== Load glTF model ==========
    LOG_INFO("Loading glTF model: {}", model_path);
    auto gltf_model = resources->LoadGLTF(model_path);
    if (!gltf_model || !gltf_model->IsLoaded()) {
        LOG_ERROR("Failed to load glTF model: {}", model_path);
        return -1;
    }

    LOG_INFO("Model loaded: {} meshes, {} instances, {} materials, {} textures",
               gltf_model->GetMeshes().size(),
               gltf_model->GetMeshInstances().size(),
               gltf_model->GetMaterials().size(),
               gltf_model->GetTextures().size());

    // ========== Register textures with render assets ==========
    std::unordered_map<std::string, TextureHandle> texture_handles;
    for (const auto& tex : gltf_model->GetTextures()) {
        TextureHandle handle = assets->RegisterTexture(tex, tex->GetPath());
        if (handle != INVALID_TEXTURE) {
            texture_handles[tex->GetPath()] = handle;
            LOG_DEBUG("Registered texture: {} -> handle={}", tex->GetPath(), handle);
        }
    }

    // ========== Create PBR pipeline ==========
    auto pbr_pipeline = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang"),
        leisure::examples::ShaderPath(argv[0], "pbr.frag.slang"));
    if (!pbr_pipeline) {
        LOG_ERROR("Failed to create PBR pipeline");
        return -1;
    }

    // ========== Load environment map and generate IBL textures ==========
    TextureHandle skybox_handle = INVALID_TEXTURE;
    TextureHandle ibl_irradiance_handle = INVALID_TEXTURE;
    TextureHandle ibl_prefiltered_handle = INVALID_TEXTURE;
    TextureHandle ibl_brdf_lut_handle = INVALID_TEXTURE;

    EnvironmentTextureHandles environment_handles =
        assets->LoadEnvironmentMap(env_path, 512);
    if (environment_handles.IsValid()) {
        skybox_handle = environment_handles.skybox;
        ibl_irradiance_handle = environment_handles.irradiance;
        ibl_prefiltered_handle = environment_handles.prefiltered;
        ibl_brdf_lut_handle = environment_handles.brdf_lut;

        LOG_INFO("Environment textures registered: skybox={}, irradiance={}, prefiltered={}, brdfLUT={}",
                   skybox_handle, ibl_irradiance_handle, ibl_prefiltered_handle, ibl_brdf_lut_handle);
    } else {
        LOG_WARN("Failed to load environment map, IBL will be disabled");
    }

    RenderEnvironment environment;
    environment.skybox = skybox_handle;
    environment.irradiance = ibl_irradiance_handle;
    environment.prefiltered = ibl_prefiltered_handle;
    environment.brdf_lut = ibl_brdf_lut_handle;
    environment.intensity = 1.0f;
    scene->SetEnvironment(environment);

    AmbientLight ambient;
    ambient.color = Vec3(0.15f, 0.15f, 0.2f);
    ambient.intensity = 1.0f;
    scene->SetAmbientLight(ambient);

    scene->ClearDirectionalLights();
    DirectionalLight key_light;
    key_light.direction = Normalize(Vec3(1.0f, 2.0f, 1.5f));
    key_light.color = Vec3(1.0f, 0.98f, 0.95f);
    key_light.intensity = 3.0f;
    scene->AddDirectionalLight(key_light);

    std::shared_ptr<SceneNode> skybox_node;
    if (render_skybox && skybox_handle != INVALID_TEXTURE) {
        MaterialPipelineDesc skybox_desc;
        skybox_desc.vertex_shader =
            leisure::examples::ShaderPath(argv[0], "skybox.vert.slang");
        skybox_desc.fragment_shader =
            leisure::examples::ShaderPath(argv[0], "skybox.frag.slang");
        skybox_desc.pipeline_state.cull_mode = CullMode::None;
        skybox_desc.pipeline_state.depth_test_enable = false;
        skybox_desc.pipeline_state.depth_write_enable = false;
        skybox_desc.pipeline_state.depth_compare_op = DepthCompareOp::Always;

        auto skybox_pipeline = assets->LoadMaterialPipeline(skybox_desc);
        if (!skybox_pipeline) {
            LOG_ERROR("Failed to create skybox pipeline");
            return -1;
        }

        MeshData skybox_mesh;
        skybox_mesh.vertices.resize(3);
        skybox_mesh.vertices[0].position = Vec3(-1.0f, -1.0f, 0.0f);
        skybox_mesh.vertices[1].position = Vec3( 3.0f, -1.0f, 0.0f);
        skybox_mesh.vertices[2].position = Vec3(-1.0f,  3.0f, 0.0f);
        MeshHandle skybox_mesh_handle = assets->UploadMeshData(
            skybox_mesh, "gltf_demo:skybox_triangle");
        if (skybox_mesh_handle == INVALID_MESH) {
            LOG_ERROR("Failed to upload skybox mesh");
            return -1;
        }

        skybox_node = scene->CreateNode("skybox");
        skybox_node->SetMesh(skybox_mesh_handle);

        Material skybox_material;
        skybox_material.SetPipeline(skybox_pipeline);
        skybox_material.SetTexture("gSkyboxMap", skybox_handle);
        skybox_material.SetFloat("skyboxIntensity", environment.intensity);
        skybox_node->SetMaterial(skybox_material);
    } else if (render_skybox) {
        LOG_WARN("Skybox requested but no environment skybox texture is available");
        render_skybox = false;
    }

    // ========== Create scene nodes for each sub-mesh ==========
    struct ModelRenderNode {
        std::shared_ptr<SceneNode> node;
        Mat4 instance_transform = Mat4(1.0f);
    };
    std::vector<ModelRenderNode> model_nodes;

    for (const auto& instance : gltf_model->GetMeshInstances()) {
        if (instance.mesh_index >= gltf_model->GetMeshes().size()) {
            LOG_WARN("Skipping glTF instance '{}' with invalid mesh index {}",
                        instance.name, instance.mesh_index);
            continue;
        }
        auto mesh = gltf_model->GetMeshes()[instance.mesh_index];

        for (uint32_t si = 0; si < mesh->GetSubMeshCount(); ++si) {
            const auto& submesh = mesh->GetSubMeshes()[si];

            MeshHandle mesh_handle = assets->UploadMesh(
                mesh, si,
                "gltf:" + model_path + ":" +
                    std::to_string(instance.mesh_index) + ":" +
                    std::to_string(si));
            if (mesh_handle == INVALID_MESH) {
                LOG_ERROR("Failed to create mesh for sub-mesh {}", si);
                continue;
            }

            const std::string node_name = instance.name + "/" +
                (submesh.name.empty() ?
                    "prim_" + std::to_string(si) : submesh.name);
            auto node = scene->CreateNode(node_name);

            node->SetMesh(mesh_handle);
            node->SetSubmeshIndex(si);

            Material material;
            material.SetPipeline(pbr_pipeline);
            material.SetInt("useIBL", (ibl_irradiance_handle != INVALID_TEXTURE &&
                                       ibl_prefiltered_handle != INVALID_TEXTURE &&
                                       ibl_brdf_lut_handle != INVALID_TEXTURE) ? 1 : 0);

            if (submesh.material_index >= 0 &&
                submesh.material_index < static_cast<int>(gltf_model->GetMaterials().size())) {
                const auto& mat = gltf_model->GetMaterials()[submesh.material_index];
                material = *mat;
                material.SetPipeline(pbr_pipeline);

                struct TextureUseFlag {
                    const char* texture_name;
                    const char* use_flag_name;
                };
                const TextureUseFlag texture_use_flags[] = {
                    {"gAlbedoMap", "useAlbedoTexture"},
                    {"gNormalMap", "useNormalTexture"},
                    {"gMetallicRoughnessMap", "useMetallicRoughnessTexture"},
                    {"gOcclusionMap", "useOcclusionTexture"},
                    {"gEmissiveMap", "useEmissiveTexture"},
                };

                for (const auto& flag : texture_use_flags) {
                    material.SetInt(flag.use_flag_name, 0);
                    const std::string& texture_path = mat->GetTexturePath(flag.texture_name);
                    if (texture_path.empty()) continue;

                    auto it = texture_handles.find(texture_path);
                    if (it != texture_handles.end()) {
                        material.SetTexture(flag.texture_name, it->second);
                        material.SetInt(flag.use_flag_name, 1);
                    }
                }

                LOG_DEBUG("Material '{}': {} texture path(s)",
                             mat->GetName(), mat->GetTexturePaths().size());
            } else {
                material.SetVector4("baseColorFactor", Vec4(0.8f, 0.8f, 0.8f, 1.0f));
                material.SetFloat("metallicFactor", 0.0f);
                material.SetFloat("roughnessFactor", 0.8f);
                material.SetFloat("occlusionStrength", 1.0f);
                material.SetFloat("emissiveStrength", 0.0f);
                material.SetFloat("iblIntensity", 1.0f);
                material.SetInt("useAlbedoTexture", 0);
                material.SetInt("useNormalTexture", 0);
                material.SetInt("useMetallicRoughnessTexture", 0);
                material.SetInt("useOcclusionTexture", 0);
                material.SetInt("useEmissiveTexture", 0);
            }

            material.SetInt("useIBL", (ibl_irradiance_handle != INVALID_TEXTURE &&
                                       ibl_prefiltered_handle != INVALID_TEXTURE &&
                                       ibl_brdf_lut_handle != INVALID_TEXTURE) ? 1 : 0);
            material.SetTexture("gIrradianceMap", ibl_irradiance_handle);
            material.SetTexture("gPrefilteredMap", ibl_prefiltered_handle);
            material.SetTexture("gBRDFLUT", ibl_brdf_lut_handle);
            material.SetVector3("lightDir", Normalize(Vec3(1.0f, 2.0f, 1.5f)));
            material.SetVector3("lightColor", Vec3(1.0f, 0.98f, 0.95f));
            material.SetFloat("lightIntensity", 3.0f);
            material.SetVector3("ambientColor", Vec3(0.15f, 0.15f, 0.2f));
            material.SetMatrix4("modelMatrix", instance.transform);
            node->SetMaterial(material);

            model_nodes.push_back({node, instance.transform});
        }
    }

    if (model_nodes.empty()) {
        LOG_ERROR("No meshes created from glTF model");
        return -1;
    }

    LOG_INFO("Created {} scene nodes from glTF model", model_nodes.size());

    // ========== Orbit camera & input state ==========
    Camera::Config camera_config;
    camera_config.fov = Radians(60.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    camera_config.position =
        Vec3(0.0f, std::sin(0.2f) * 2.0f, std::cos(0.2f) * 2.0f);
    Camera camera(camera_config);
    scene->SetActiveCamera(&camera);

    CameraController::Config camera_controller_config;
    camera_controller_config.mode = CameraControlMode::Orbit;
    camera_controller_config.look_sensitivity = 0.005f;
    camera_controller_config.zoom_sensitivity = 0.75f;
    camera_controller_config.min_distance = 0.5f;
    camera_controller_config.max_distance = 20.0f;
    camera_controller_config.min_pitch = Radians(-86.0f);
    camera_controller_config.max_pitch = Radians(86.0f);
    CameraController camera_controller(&camera, camera_controller_config);
    camera_controller.SetTarget(Vec3(0.0f));

    float rotation_angle = 0.0f;

    // Mouse state tracking
    bool mouse_down = false;
    Vec2 last_mouse_position(0.0f);

    engine.SetUpdateCallback([&](float delta_time) {
        const IKeyboardDevice* keyboard = input->GetKeyboard();
        const IMouseDevice* mouse = input->GetMouse();
        // Handle spacebar toggle
        if (keyboard->WasKeyPressedThisFrame(KeyCode::Space)) {
            auto_rotate = !auto_rotate;
            LOG_INFO("Auto-rotation: {}", auto_rotate ? "ON" : "OFF");
        }

        if (skybox_node) {
            if (keyboard->WasKeyPressedThisFrame(KeyCode::B)) {
                render_skybox = !render_skybox;
                skybox_node->SetVisible(render_skybox);
                LOG_INFO("Skybox: {}", render_skybox ? "ON" : "OFF");
            }
        }

        // Handle ESC to close
        if (keyboard->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
            return;
        }

        // Mouse orbit via engine input.
        bool left_pressed = mouse->IsButtonDown(MouseButton::Left);
        const Vec2 mouse_position = mouse->GetPosition();

        if (left_pressed && !mouse_down) {
            mouse_down = true;
            last_mouse_position = mouse_position;
        } else if (left_pressed && mouse_down) {
            const Vec2 delta = mouse_position - last_mouse_position;

            camera_controller.ProcessMouseMovement(-delta.x, -delta.y);

            last_mouse_position = mouse_position;
        } else if (!left_pressed) {
            mouse_down = false;
        }

        const float scroll = mouse->GetScrollDelta().y;
        if (std::abs(scroll) > 0.0001f) {
            camera_controller.ProcessScroll(scroll);
        }

        // +/- keys for zoom
        if (keyboard->IsKeyDown(KeyCode::Equal)) {
            camera_controller.SetDistance(
                camera_controller.GetDistance() - 2.0f * delta_time);
        }
        if (keyboard->IsKeyDown(KeyCode::Minus)) {
            camera_controller.SetDistance(
                camera_controller.GetDistance() + 2.0f * delta_time);
        }
        camera_controller.Update(delta_time);

        // Auto-rotation
        if (auto_rotate) {
            rotation_angle += Radians(30.0f) * delta_time;
        }

        const Mat4 animation_transform = Rotate(
            Mat4(1.0f), rotation_angle, Vec3(0.0f, 1.0f, 0.0f));

        // Compute view-projection
        const int win_width = std::max(1, window->GetFramebufferWidth());
        const int win_height = std::max(1, window->GetFramebufferHeight());
        float aspect = static_cast<float>(win_width) / static_cast<float>(win_height);

        camera.SetAspectRatio(aspect);
        const Mat4& view = camera.GetViewMatrix();
        const Mat4& proj = camera.GetProjectionMatrix();

        const Vec3 cam_pos = camera.GetPosition();

        if (skybox_node) {
            skybox_node->SetViewProjection(proj * Mat4(Mat3(view)), cam_pos);
        }

        for (auto& model_node : model_nodes) {
            if (Material* material = model_node.node->GetMaterial()) {
                material->SetMatrix4(
                    "modelMatrix",
                    animation_transform * model_node.instance_transform);
                material->SetVector3("cameraPos", cam_pos);
            }
        }
    });

    // Run
    engine.Run();

    LOG_INFO("Application exited successfully");
    return 0;
}
