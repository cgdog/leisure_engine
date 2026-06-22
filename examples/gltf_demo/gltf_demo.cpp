#define GLM_FORCE_DEPTH_ZERO_TO_ONE 1
#include <leisure/core/engine.h>
#include <leisure/core/window.h>
#include <leisure/core/resource_manager.h>
#include <leisure/scene/scene.h>
#include <leisure/scene/node.h>
#include <leisure/render/renderer.h>
#include <spdlog/spdlog.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>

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
 * - HDR environment map with IBL (irradiance, prefiltered specular, BRDF LUT)
 *
 * Controls:
 * - Left mouse drag: Orbit camera
 * - Scroll: Zoom in/out
 * - Space: Toggle auto-rotation
 * - +/- : Zoom in/out
 * - ESC: Exit
 */

// Simple orbit camera state
struct OrbitCamera {
    float azimuth = 0.0f;
    float elevation = 0.4f;
    float distance = 3.0f;
    glm::vec3 target = glm::vec3(0.0f, 0.0f, 0.0f);

    float fov = glm::radians(60.0f);
    float near_plane = 0.05f;
    float far_plane = 100.0f;

    glm::mat4 GetViewMatrix() const {
        float x = distance * std::cos(elevation) * std::sin(azimuth);
        float y = distance * std::sin(elevation);
        float z = distance * std::cos(elevation) * std::cos(azimuth);
        glm::vec3 eye = target + glm::vec3(x, y, z);
        return glm::lookAt(eye, target, glm::vec3(0.0f, 1.0f, 0.0f));
    }

    glm::mat4 GetProjectionMatrix(float aspect) const {
        return glm::perspective(fov, aspect, near_plane, far_plane);
    }

    glm::vec3 GetPosition() const {
        float x = distance * std::cos(elevation) * std::sin(azimuth);
        float y = distance * std::sin(elevation);
        float z = distance * std::cos(elevation) * std::cos(azimuth);
        return target + glm::vec3(x, y, z);
    }
};

// Path to the gltf_demo directory (next to the executable)
static std::string GetAssetDir() {
    return "/Users/bytedance/Code/cg/leisure_engine/examples/gltf_demo/";
}

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("=== glTF PBR Demo - DamagedHelmet ===");

    std::string asset_dir = GetAssetDir();
    std::string model_path = asset_dir + "DamagedHelmet.glb";
    std::string env_path = asset_dir + "environment.hdr";

    // Allow overriding paths from command line
    if (argc > 1) model_path = argv[1];
    if (argc > 2) env_path = argv[2];

    SPDLOG_INFO("Model path: {}", model_path);
    SPDLOG_INFO("Env map path: {}", env_path);

    EngineConfig config;
    config.window_title = "Leisure Engine - glTF PBR Demo (DamagedHelmet)";
    config.window_width = 1280;
    config.window_height = 720;

    Engine engine;
    if (!engine.Initialize(config)) {
        SPDLOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* renderer = engine.GetRenderer();
    auto* device = engine.GetDevice();
    auto* window = engine.GetWindow();

    // ========== Load glTF model ==========
    ResourceManager resource_mgr(device);

    SPDLOG_INFO("Loading glTF model: {}", model_path);
    auto gltf_model = resource_mgr.LoadGLTF(model_path);
    if (!gltf_model || !gltf_model->IsLoaded()) {
        SPDLOG_ERROR("Failed to load glTF model: {}", model_path);
        return -1;
    }

    SPDLOG_INFO("Model loaded: {} meshes, {} materials, {} textures",
               gltf_model->GetMeshes().size(),
               gltf_model->GetMaterials().size(),
               gltf_model->GetTextures().size());

    // ========== Register textures with renderer ==========
    std::unordered_map<std::string, TextureHandle> texture_handles;
    for (const auto& tex : gltf_model->GetTextures()) {
        TextureHandle handle = renderer->RegisterTexture(
            tex->GetRHITexture(), tex->GetRHISampler());
        if (handle != INVALID_TEXTURE) {
            texture_handles[tex->GetPath()] = handle;
            SPDLOG_DEBUG("Registered texture: {} -> handle={}", tex->GetPath(), handle);
        }
    }

    // ========== Load PBR shaders ==========
    std::string shader_dir = "/Users/bytedance/Code/cg/leisure_engine/shaders/";
    ShaderHandle pbr_vert = renderer->LoadShader(
        shader_dir + "pbr.vert.slang", "main");
    ShaderHandle pbr_frag = renderer->LoadShader(
        shader_dir + "pbr.frag.slang", "main");

    if (pbr_vert == INVALID_SHADER || pbr_frag == INVALID_SHADER) {
        SPDLOG_ERROR("Failed to load PBR shaders");
        return -1;
    }

    // ========== Create PBR pipeline ==========
    PipelineHandle pbr_pipeline = renderer->CreatePBRPipeline(pbr_vert, pbr_frag);
    if (pbr_pipeline == INVALID_PIPELINE) {
        SPDLOG_ERROR("Failed to create PBR pipeline");
        return -1;
    }

    // ========== Load environment map and generate IBL textures ==========
    std::shared_ptr<Texture> ibl_irradiance;
    std::shared_ptr<Texture> ibl_prefiltered;
    std::shared_ptr<Texture> ibl_brdf_lut;

    TextureHandle ibl_irradiance_handle = INVALID_TEXTURE;
    TextureHandle ibl_prefiltered_handle = INVALID_TEXTURE;
    TextureHandle ibl_brdf_lut_handle = INVALID_TEXTURE;

    if (resource_mgr.LoadEnvironmentMap(env_path, 512, ibl_irradiance, ibl_prefiltered, ibl_brdf_lut)) {
        ibl_irradiance_handle = renderer->RegisterTexture(
            ibl_irradiance->GetRHITexture(), ibl_irradiance->GetRHISampler());
        ibl_prefiltered_handle = renderer->RegisterTexture(
            ibl_prefiltered->GetRHITexture(), ibl_prefiltered->GetRHISampler());
        ibl_brdf_lut_handle = renderer->RegisterTexture(
            ibl_brdf_lut->GetRHITexture(), ibl_brdf_lut->GetRHISampler());

        SPDLOG_INFO("IBL textures registered: irradiance={}, prefiltered={}, brdfLUT={}",
                   ibl_irradiance_handle, ibl_prefiltered_handle, ibl_brdf_lut_handle);
    } else {
        SPDLOG_WARN("Failed to load environment map, IBL will be disabled");
    }

    // ========== Create scene nodes for each sub-mesh ==========
    std::vector<std::shared_ptr<SceneNode>> model_nodes;

    for (size_t mi = 0; mi < gltf_model->GetMeshes().size(); ++mi) {
        auto mesh = gltf_model->GetMeshes()[mi];

        for (uint32_t si = 0; si < mesh->GetSubMeshCount(); ++si) {
            const auto& submesh = mesh->GetSubMeshes()[si];

            MeshData mesh_data = mesh->ToMeshData(si);
            MeshHandle mesh_handle = renderer->CreateMesh(mesh_data);
            if (mesh_handle == INVALID_MESH) {
                SPDLOG_ERROR("Failed to create mesh for sub-mesh {}", si);
                continue;
            }

            auto node = scene->CreateNode(submesh.name.empty() ?
                "mesh_" + std::to_string(mi) + "_prim_" + std::to_string(si) : submesh.name);

            node->SetMesh(mesh_handle);
            node->SetPipeline(pbr_pipeline);
            node->SetSubmeshIndex(si);

            // PBR material setup
            PBRMaterialParams pbr_params;
            pbr_params.use_ibl = (ibl_irradiance_handle != INVALID_TEXTURE &&
                                  ibl_prefiltered_handle != INVALID_TEXTURE &&
                                  ibl_brdf_lut_handle != INVALID_TEXTURE) ? 1 : 0;

            if (submesh.material_index >= 0 &&
                submesh.material_index < static_cast<int>(gltf_model->GetMaterials().size())) {
                const auto& mat = gltf_model->GetMaterials()[submesh.material_index];
                const auto& info = mat->GetPBRInfo();

                pbr_params.base_color = info.base_color;
                pbr_params.metallic = info.metallic;
                pbr_params.roughness = info.roughness;
                pbr_params.occlusion_strength = info.ao;

                // Bind textures
                if (!info.albedo_texture.empty()) {
                    auto it = texture_handles.find(info.albedo_texture);
                    if (it != texture_handles.end()) {
                        pbr_params.albedo_texture = it->second;
                        pbr_params.use_albedo_texture = 1;
                    }
                }
                if (!info.normal_texture.empty()) {
                    auto it = texture_handles.find(info.normal_texture);
                    if (it != texture_handles.end()) {
                        pbr_params.normal_texture = it->second;
                        pbr_params.use_normal_texture = 1;
                    }
                }
                if (!info.metallic_roughness_texture.empty()) {
                    auto it = texture_handles.find(info.metallic_roughness_texture);
                    if (it != texture_handles.end()) {
                        pbr_params.metallic_roughness_texture = it->second;
                        pbr_params.use_metallic_roughness_texture = 1;
                    }
                }
                if (!info.occlusion_texture.empty()) {
                    auto it = texture_handles.find(info.occlusion_texture);
                    if (it != texture_handles.end()) {
                        pbr_params.occlusion_texture = it->second;
                        pbr_params.use_occlusion_texture = 1;
                    }
                }
                if (!info.emissive_texture.empty()) {
                    auto it = texture_handles.find(info.emissive_texture);
                    if (it != texture_handles.end()) {
                        pbr_params.emissive_texture = it->second;
                        pbr_params.use_emissive_texture = 1;
                    }
                }

                SPDLOG_DEBUG("Material '{}': baseColor=({:.2f},{:.2f},{:.2f},{:.2f}), metallic={:.2f}, roughness={:.2f}",
                           mat->GetName(),
                           info.base_color.r, info.base_color.g, info.base_color.b, info.base_color.a,
                           info.metallic, info.roughness);
            } else {
                pbr_params.base_color = glm::vec4(0.8f, 0.8f, 0.8f, 1.0f);
                pbr_params.metallic = 0.0f;
                pbr_params.roughness = 0.8f;
            }

            node->SetPBRMaterial(pbr_params);

            // Set IBL textures (shared across all nodes)
            node->SetIBLIrradiance(ibl_irradiance_handle);
            node->SetIBLPrefiltered(ibl_prefiltered_handle);
            node->SetIBLBRDFLUT(ibl_brdf_lut_handle);

            // PBR lighting defaults
            PBRLightingParams pbr_lighting;
            pbr_lighting.light_dir = glm::normalize(glm::vec3(1.0f, 2.0f, 1.5f));
            pbr_lighting.light_color = glm::vec3(1.0f, 0.98f, 0.95f);
            pbr_lighting.light_intensity = 3.0f;
            pbr_lighting.ambient_color = glm::vec3(0.15f, 0.15f, 0.2f);
            node->SetPBRLighting(pbr_lighting);

            model_nodes.push_back(node);
        }
    }

    if (model_nodes.empty()) {
        SPDLOG_ERROR("No meshes created from glTF model");
        return -1;
    }

    SPDLOG_INFO("Created {} scene nodes from glTF model", model_nodes.size());

    // ========== Orbit camera & input state ==========
    OrbitCamera orbit_camera;
    orbit_camera.distance = 2.0f;
    orbit_camera.elevation = 0.2f;

    GLFWwindow* glfw_window = static_cast<GLFWwindow*>(window->GetNativeWindow());

    float rotation_angle = 0.0f;
    bool auto_rotate = true;

    // Mouse state tracking
    bool mouse_down = false;
    double last_mouse_x = 0.0;
    double last_mouse_y = 0.0;

    engine.SetRenderCallback([&](float delta_time) {
        // Handle spacebar toggle
        static bool space_was_pressed = false;
        bool space_pressed = glfwGetKey(glfw_window, GLFW_KEY_SPACE) == GLFW_PRESS;
        if (space_pressed && !space_was_pressed) {
            auto_rotate = !auto_rotate;
            SPDLOG_INFO("Auto-rotation: {}", auto_rotate ? "ON" : "OFF");
        }
        space_was_pressed = space_pressed;

        // Handle ESC to close
        if (glfwGetKey(glfw_window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(glfw_window, GLFW_TRUE);
            return;
        }

        // Mouse orbit via GLFW polling
        bool left_pressed = glfwGetMouseButton(glfw_window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        double mx, my;
        glfwGetCursorPos(glfw_window, &mx, &my);

        if (left_pressed && !mouse_down) {
            mouse_down = true;
            last_mouse_x = mx;
            last_mouse_y = my;
        } else if (left_pressed && mouse_down) {
            float dx = static_cast<float>(mx - last_mouse_x);
            float dy = static_cast<float>(my - last_mouse_y);

            orbit_camera.azimuth -= dx * 0.005f;
            orbit_camera.elevation += dy * 0.005f;
            orbit_camera.elevation = std::max(-1.5f, std::min(orbit_camera.elevation, 1.5f));

            last_mouse_x = mx;
            last_mouse_y = my;
        } else if (!left_pressed) {
            mouse_down = false;
        }

        // +/- keys for zoom
        if (glfwGetKey(glfw_window, GLFW_KEY_EQUAL) == GLFW_PRESS) {
            orbit_camera.distance -= 2.0f * delta_time;
        }
        if (glfwGetKey(glfw_window, GLFW_KEY_MINUS) == GLFW_PRESS) {
            orbit_camera.distance += 2.0f * delta_time;
        }
        orbit_camera.distance = std::max(0.5f, std::min(orbit_camera.distance, 20.0f));

        // Auto-rotation
        if (auto_rotate) {
            rotation_angle += glm::radians(30.0f) * delta_time;
        }

        // Update model transforms
        for (auto& node : model_nodes) {
            node->GetTransform().SetRotation(glm::vec3(0.0f, rotation_angle, 0.0f));
        }

        // Compute view-projection
        int win_width, win_height;
        glfwGetFramebufferSize(glfw_window, &win_width, &win_height);
        float aspect = static_cast<float>(win_width) / static_cast<float>(win_height);

        glm::mat4 view = orbit_camera.GetViewMatrix();
        glm::mat4 proj = orbit_camera.GetProjectionMatrix(aspect);

        FrameParams frame;
        frame.view_proj = proj * view;

        glm::vec3 cam_pos = orbit_camera.GetPosition();

        for (auto& node : model_nodes) {
            auto pbr_lighting = node->GetPBRLighting();
            pbr_lighting.camera_pos = cam_pos;
            node->SetPBRLighting(pbr_lighting);
            node->SetFrameParams(frame);
        }
    });

    // Run
    engine.Run();

    SPDLOG_INFO("Application exited successfully");
    return 0;
}
