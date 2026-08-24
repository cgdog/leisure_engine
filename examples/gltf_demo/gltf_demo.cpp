#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/window.h>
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
    GLTFDemoController(IWindow* window, InputSystem* input,
                       SceneNodeHandle model_root,
                       Scene* scene,
                       SceneNodeHandle skybox_node,
                       bool render_skybox, bool auto_rotate,
                       leisure::examples::ExampleRuntime* runtime)
        : window_(window),
          input_(input),
          model_root_(model_root),
          scene_(scene),
          skybox_node_(skybox_node),
          render_skybox_(render_skybox),
          auto_rotate_(auto_rotate),
          runtime_(runtime) {}

    void OnUpdate(SceneNode&, float delta_time) override {
        if (!window_ || !input_) {
            return;
        }
        InputActionMap* gameplay =
            input_->FindActionMap(DefaultInputActions::kMap);
        if (!gameplay) {
            return;
        }
        InputAction* toggle_rotation =
            gameplay->FindAction(DefaultInputActions::kJump);
        InputAction* quit = gameplay->FindAction(DefaultInputActions::kPause);
        InputAction* toggle_skybox = gameplay->FindAction("ToggleSkybox");
        if (toggle_rotation && toggle_rotation->WasPressedThisFrame()) {
            auto_rotate_ = !auto_rotate_;
            LOG_INFO("Auto-rotation: {}", auto_rotate_ ? "ON" : "OFF");
        }

        SceneNode* skybox_node =
            scene_ ? scene_->GetNode(skybox_node_) : nullptr;
        if (skybox_node && toggle_skybox &&
            toggle_skybox->WasPressedThisFrame()) {
            render_skybox_ = !render_skybox_;
            skybox_node->SetVisible(render_skybox_);
            LOG_INFO("Skybox: {}", render_skybox_ ? "ON" : "OFF");
        }

        if (quit && quit->WasPressedThisFrame()) {
            window_->RequestClose();
            return;
        }

        const float update_delta_time =
            runtime_ ? runtime_->DeltaTime(delta_time) : delta_time;
        if (auto_rotate_) {
            rotation_angle_ += Radians(30.0f) * update_delta_time;
        }
        const Mat4 animation_transform = Rotate(
            Mat4(1.0f), rotation_angle_, Vec3(0.0f, 1.0f, 0.0f));
        if (SceneNode* model_root =
                scene_ ? scene_->GetNode(model_root_) : nullptr) {
            model_root->GetTransform().SetLocalMatrix(animation_transform);
        }
    }

private:
    IWindow* window_ = nullptr;
    InputSystem* input_ = nullptr;
    SceneNodeHandle model_root_;
    Scene* scene_ = nullptr;
    SceneNodeHandle skybox_node_;
    bool render_skybox_ = true;
    bool auto_rotate_ = true;
    leisure::examples::ExampleRuntime* runtime_ = nullptr;
    float rotation_angle_ = 0.0f;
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

    std::string model_path = "game://gltf_demo/DamagedHelmet.glb";
    const std::string hdr_env_path = "game://gltf_demo/environment.hdr";
    const std::string exr_env_path = "game://gltf_demo/quarry_01_1k.exr";
    std::string env_path = hdr_env_path;
    bool render_skybox = true;
    bool auto_rotate = true;
    PresentationPolicy presentation_policy =
        PresentationPolicy::Synchronized;

    std::vector<std::string> positional_args;
    for (const std::string& arg : runtime.Options().positional_args) {
        if (arg == "--no-skybox") {
            render_skybox = false;
        } else if (arg == "--no-auto-rotate") {
            auto_rotate = false;
        } else if (arg == "--exr-env") {
            env_path = exr_env_path;
        } else if (arg == "--no-vsync") {
            presentation_policy =
                PresentationPolicy::UncappedAllowTearing;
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
    LOG_INFO("Presentation: {}",
             presentation_policy == PresentationPolicy::Synchronized
                 ? "synchronized"
                 : "uncapped, tearing allowed");

    EngineConfig config;
    config.window_title = "Leisure Engine - glTF PBR Demo (DamagedHelmet)";
    config.window_width = 1280;
    config.window_height = 720;
    config.presentation_policy = presentation_policy;
    config.enable_performance_stats = true;
    config.input.default_actions.secondary = {
        InputBinding::CreateMouseButton(MouseButton::Left)};
    leisure::examples::ApplyExampleRuntimeOptions(runtime.Options(), &config);

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();

    // ========== Load glTF model ==========
    LOG_INFO("Loading glTF model: {}", model_path);
    const ModelLoadResult model = engine.LoadModel(model_path);
    if (!model) {
        LOG_ERROR("Failed to load model '{}': {}", model_path, model.error);
        return -1;
    }

    // ========== Load environment map, apply IBL, and optionally add skybox ==========
    SceneNode* skybox_node = nullptr;
    if (!engine.LoadEnvironmentMap(
            env_path, 512, 1.0f, render_skybox, &skybox_node)) {
        LOG_WARN("Failed to load environment map, IBL will be disabled");
        render_skybox = false;
    } else if (render_skybox && !skybox_node) {
        LOG_WARN("Skybox requested but could not be created");
        render_skybox = false;
    }

    auto* ambient_light =
        scene->CreateLightForSetup(
            "ambient_light", LightComponentType::Ambient);
    ambient_light->SetColor(Vec3(0.15f, 0.15f, 0.2f));
    ambient_light->SetIntensity(1.0f);

    auto* key_light =
        scene->CreateLightForSetup(
            "key_light", LightComponentType::Directional);
    key_light->SetDirection(Vec3(1.0f, 2.0f, 1.5f));
    key_light->SetColor(Vec3(1.0f, 0.98f, 0.95f));
    key_light->SetIntensity(3.0f);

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
    camera_controller_config.enable_movement = false;

    auto controller_node = scene->CreateNodeForSetup("gltf_demo_controller");
    InputActionMap* gameplay =
        input->FindActionMap(DefaultInputActions::kMap);
    if (!gameplay) return -1;
    InputAction& toggle_skybox =
        gameplay->AddAction("ToggleSkybox", InputActionValueType::Button);
    toggle_skybox.AddBinding(InputBinding::CreateKey(KeyCode::B));
    const SceneNodeHandle skybox_handle =
        skybox_node ? skybox_node->GetHandle() : SceneNodeHandle{};
    controller_node->AddScript<GLTFDemoController>(
        window, input, model.root, scene,
        skybox_handle,
        render_skybox, auto_rotate, &runtime);
    CameraController* camera_controller =
        controller_node->AddScript<CameraController>(
            &camera, input, camera_controller_config);
    camera_controller->SetTarget(Vec3(0.0f));

    ApplicationCallbacks application;
    application.on_update = ([&](float) {
        runtime.Update(engine);
    });

    // Run
    engine.Run(application);

    std::string perf_report_error;
    if (!runtime.WritePerformanceReport(engine, &perf_report_error)) {
        LOG_ERROR("{}", perf_report_error);
        return -1;
    }

    LOG_INFO("Application exited successfully");
    return 0;
}
