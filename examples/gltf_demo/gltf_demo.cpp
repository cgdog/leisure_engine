#include "../example_paths.h"
#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/window.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/scene.h>
#include <leisure/scene/node.h>
#include <leisure/core/logger.h>
#include <cmath>
#include <cstddef>
#include <leisure/math/math.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace leisure;

namespace {

class GLTFDemoController final : public SceneScript {
public:
    GLTFDemoController(Engine* engine, IWindow* window, InputSystem* input,
                       CameraController* camera_controller,
                       GLTFSceneInstance model_instance,
                       std::shared_ptr<SceneNode> skybox_node,
                       bool render_skybox, bool auto_rotate,
                       leisure::examples::ExampleRuntime* runtime)
        : engine_(engine),
          window_(window),
          input_(input),
          camera_controller_(camera_controller),
          model_instance_(std::move(model_instance)),
          skybox_node_(std::move(skybox_node)),
          render_skybox_(render_skybox),
          auto_rotate_(auto_rotate),
          runtime_(runtime) {}

    void OnUpdate(SceneNode&, float delta_time) override {
        if (!window_ || !input_ || !camera_controller_) {
            return;
        }

        const IKeyboardDevice* keyboard = input_->GetKeyboard();
        const IMouseDevice* mouse = input_->GetMouse();
        if (!keyboard || !mouse) {
            return;
        }

        ToolUI* tool_ui = engine_ ? engine_->GetToolUI() : nullptr;
        const bool keyboard_captured =
            tool_ui && tool_ui->WantsKeyboardCapture();
        const bool mouse_captured = tool_ui && tool_ui->WantsMouseCapture();

        if (!keyboard_captured &&
            keyboard->WasKeyPressedThisFrame(KeyCode::Space)) {
            auto_rotate_ = !auto_rotate_;
            LOG_INFO("Auto-rotation: {}", auto_rotate_ ? "ON" : "OFF");
        }

        if (!keyboard_captured && skybox_node_ &&
            keyboard->WasKeyPressedThisFrame(KeyCode::B)) {
            render_skybox_ = !render_skybox_;
            skybox_node_->SetVisible(render_skybox_);
            LOG_INFO("Skybox: {}", render_skybox_ ? "ON" : "OFF");
        }

        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::Escape)) {
            window_->RequestClose();
            return;
        }

        const float update_delta_time =
            runtime_ ? runtime_->DeltaTime(delta_time) : delta_time;
        if (mouse_captured) {
            mouse_down_ = false;
        } else {
            const bool left_pressed = mouse->IsButtonDown(MouseButton::Left);
            const Vec2 mouse_position = mouse->GetPosition();
            if (left_pressed && !mouse_down_) {
                mouse_down_ = true;
                last_mouse_position_ = mouse_position;
            } else if (left_pressed && mouse_down_) {
                const Vec2 delta = mouse_position - last_mouse_position_;
                camera_controller_->ProcessMouseMovement(-delta.x, -delta.y);
                last_mouse_position_ = mouse_position;
            } else if (!left_pressed) {
                mouse_down_ = false;
            }

            const float scroll = mouse->GetScrollDelta().y;
            if (std::abs(scroll) > 0.0001f) {
                camera_controller_->ProcessScroll(scroll);
            }
        }

        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::Equal)) {
            camera_controller_->SetDistance(
                camera_controller_->GetDistance() -
                    2.0f * update_delta_time);
        }
        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::Minus)) {
            camera_controller_->SetDistance(
                camera_controller_->GetDistance() +
                    2.0f * update_delta_time);
        }

        camera_controller_->Update(update_delta_time);

        if (auto_rotate_) {
            rotation_angle_ += Radians(30.0f) * update_delta_time;
        }
        const Mat4 animation_transform = Rotate(
            Mat4(1.0f), rotation_angle_, Vec3(0.0f, 1.0f, 0.0f));
        model_instance_.SetModelMatrix(animation_transform);
    }

private:
    Engine* engine_ = nullptr;
    IWindow* window_ = nullptr;
    InputSystem* input_ = nullptr;
    CameraController* camera_controller_ = nullptr;
    GLTFSceneInstance model_instance_;
    std::shared_ptr<SceneNode> skybox_node_;
    bool render_skybox_ = true;
    bool auto_rotate_ = true;
    leisure::examples::ExampleRuntime* runtime_ = nullptr;
    bool mouse_down_ = false;
    float rotation_angle_ = 0.0f;
    Vec2 last_mouse_position_ = Vec2(0.0f);
};

}  // namespace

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

    auto runtime_options =
        leisure::examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        LOG_ERROR("{}", runtime_options.error_message);
        return -1;
    }
    leisure::examples::ExampleRuntime runtime(
        std::move(runtime_options));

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
    for (const std::string& arg : runtime.Options().positional_args) {
        if (arg == "--no-skybox") {
            render_skybox = false;
        } else if (arg == "--no-auto-rotate") {
            auto_rotate = false;
        } else if (arg == "--exr-env") {
            env_path = exr_env_path;
        } else {
            positional_args.push_back(arg);
        }
    }
    for (size_t i = 0; i < positional_args.size(); ++i) {
        if (positional_args[i] == "--env" && i + 1 < positional_args.size()) {
            env_path = positional_args[i + 1];
            positional_args.erase(
                positional_args.begin() + static_cast<std::ptrdiff_t>(i),
                positional_args.begin() + static_cast<std::ptrdiff_t>(i + 2));
            break;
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
    // config.graphics_backend = RHIBackend::D3D12;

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

    // ========== Create PBR shader ==========
    auto pbr_shader = assets->LoadMaterialShader(
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang"),
        leisure::examples::ShaderPath(argv[0], "pbr.frag.slang"));
    if (!pbr_shader) {
        LOG_ERROR("Failed to create PBR shader");
        return -1;
    }

    // ========== Load environment map, apply IBL, and optionally add skybox ==========
    std::shared_ptr<SceneNode> skybox_node;
    if (!engine.LoadEnvironmentMap(
            env_path, 512, 1.0f, render_skybox, &skybox_node)) {
        LOG_WARN("Failed to load environment map, IBL will be disabled");
        render_skybox = false;
    } else if (render_skybox && !skybox_node) {
        LOG_WARN("Skybox requested but could not be created");
        render_skybox = false;
    }

    auto* ambient_light =
        scene->CreateLight("ambient_light", LightComponentType::Ambient);
    ambient_light->SetColor(Vec3(0.15f, 0.15f, 0.2f));
    ambient_light->SetIntensity(1.0f);

    auto* key_light =
        scene->CreateLight("key_light", LightComponentType::Directional);
    key_light->SetDirection(Vec3(1.0f, 2.0f, 1.5f));
    key_light->SetColor(Vec3(1.0f, 0.98f, 0.95f));
    key_light->SetIntensity(3.0f);

    // ========== Create render nodes for the glTF scene ==========
    GLTFSceneInstance model_instance =
        assets->CreateGLTFSceneInstance(scene, gltf_model, pbr_shader,
                                        model_path);
    if (model_instance.IsEmpty()) {
        LOG_ERROR("No meshes created from glTF model");
        return -1;
    }

    LOG_INFO("Created {} render nodes from glTF model",
             model_instance.GetNodeCount());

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

    auto controller_node = scene->CreateNode("gltf_demo_controller");
    controller_node->AddScript<GLTFDemoController>(
        &engine, window, input, &camera_controller, model_instance, skybox_node,
        render_skybox, auto_rotate, &runtime);

    engine.SetUpdateCallback([&](float) {
        runtime.Update(engine);
    });

    // Run
    engine.Run();

    std::string perf_report_error;
    if (!runtime.WritePerformanceReport(engine, &perf_report_error)) {
        LOG_ERROR("{}", perf_report_error);
        return -1;
    }

    LOG_INFO("Application exited successfully");
    return 0;
}
