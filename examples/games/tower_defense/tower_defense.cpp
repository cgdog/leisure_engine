#include "../../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/game_ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <GLFW/glfw3.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

using namespace leisure;

namespace {

constexpr float kGroundY = 0.0f;

enum class EnemyKind {
    Scout = 0,
    Grunt,
    Siege,
};

enum class TowerKind {
    Bolt = 0,
    Mortar,
    Frost,
};

struct MeshSet {
    MeshHandle cube = INVALID_MESH;
    MeshHandle sphere = INVALID_MESH;
    MeshHandle icosphere = INVALID_MESH;
    MeshHandle capsule = INVALID_MESH;
    MeshHandle cylinder = INVALID_MESH;
    MeshHandle cone = INVALID_MESH;
};

struct EnemySpec {
    std::string_view name;
    float health = 10.0f;
    float speed = 1.0f;
    int reward = 4;
    int life_damage = 1;
    MeshHandle mesh = INVALID_MESH;
    glm::vec3 scale = glm::vec3(1.0f);
    glm::vec4 color = glm::vec4(1.0f);
};

struct TowerSpec {
    std::string_view name;
    int cost = 40;
    float range = 6.0f;
    float damage = 10.0f;
    float fire_interval = 0.8f;
    float projectile_speed = 12.0f;
    float splash_radius = 0.0f;
    float slow_seconds = 0.0f;
    glm::vec4 color = glm::vec4(1.0f);
};

struct SpawnEvent {
    float time = 0.0f;
    EnemyKind kind = EnemyKind::Grunt;
};

struct Wave {
    std::vector<SpawnEvent> spawns;
};

struct Enemy {
    EnemyKind kind = EnemyKind::Grunt;
    float health = 1.0f;
    float max_health = 1.0f;
    float path_distance = 0.0f;
    float slow_timer = 0.0f;
    bool alive = true;
    bool reached_core = false;
    std::shared_ptr<SceneNode> body;
    std::shared_ptr<SceneNode> health_bar;
};

struct Tower {
    TowerKind kind = TowerKind::Bolt;
    glm::vec2 position = glm::vec2(0.0f);
    float cooldown = 0.0f;
    int pad_index = -1;
    std::shared_ptr<SceneNode> base;
    std::shared_ptr<SceneNode> head;
};

struct Projectile {
    glm::vec3 position = glm::vec3(0.0f);
    glm::vec3 velocity = glm::vec3(0.0f);
    glm::vec3 impact_position = glm::vec3(0.0f);
    float time_to_impact = 0.0f;
    float damage = 0.0f;
    float splash_radius = 0.0f;
    float slow_seconds = 0.0f;
    size_t target_index = 0;
    bool active = true;
    std::shared_ptr<SceneNode> node;
};

struct TowerPad {
    glm::vec2 position = glm::vec2(0.0f);
    int tower_index = -1;
    std::shared_ptr<SceneNode> node;
};

struct OrbitCameraState {
    glm::vec3 target = glm::vec3(0.0f);
    float yaw = glm::radians(42.0f);
    float pitch = glm::radians(52.0f);
    float distance = 31.0f;
};

MaterialParameters MakeMaterial(
    const glm::vec4& color, float roughness = 0.64f,
    float metallic = 0.0f) {
    MaterialParameters material;
    material.SetVector4("baseColorFactor", color);
    material.SetFloat("metallicFactor", metallic);
    material.SetFloat("roughnessFactor", roughness);
    material.SetFloat("occlusionStrength", 1.0f);
    material.SetFloat("emissiveStrength", 0.0f);
    material.SetInt("useAlbedoTexture", 0);
    material.SetInt("useNormalTexture", 0);
    material.SetInt("useMetallicRoughnessTexture", 0);
    material.SetInt("useOcclusionTexture", 0);
    material.SetInt("useEmissiveTexture", 0);
    material.SetInt("useIBL", 0);
    return material;
}

std::shared_ptr<SceneNode> AddNode(
    Scene* scene, PipelineHandle pipeline, MeshHandle mesh,
    std::string name, const glm::vec3& position, const glm::vec3& scale,
    const glm::vec4& color,
    const glm::vec3& rotation = glm::vec3(0.0f)) {
    auto node = scene->CreateNode(name);
    node->SetMesh(mesh);
    node->SetPipeline(pipeline);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetScale(scale);
    node->GetTransform().SetRotation(rotation);
    node->SetMaterial(MakeMaterial(color));
    return node;
}

float Distance2D(const glm::vec2& a, const glm::vec2& b) {
    return glm::length(a - b);
}

float PathLength(const std::vector<glm::vec2>& path) {
    float length = 0.0f;
    for (size_t i = 1; i < path.size(); ++i) {
        length += Distance2D(path[i - 1], path[i]);
    }
    return length;
}

glm::vec2 PositionOnPath(const std::vector<glm::vec2>& path, float distance) {
    if (path.empty()) return glm::vec2(0.0f);
    float remaining = std::max(0.0f, distance);
    for (size_t i = 1; i < path.size(); ++i) {
        const float segment_length = Distance2D(path[i - 1], path[i]);
        if (remaining <= segment_length) {
            const float t =
                segment_length > 0.0001f ? remaining / segment_length : 0.0f;
            return glm::mix(path[i - 1], path[i], t);
        }
        remaining -= segment_length;
    }
    return path.back();
}

glm::vec2 DirectionOnPath(const std::vector<glm::vec2>& path, float distance) {
    if (path.size() < 2) return glm::vec2(0.0f, 1.0f);
    float remaining = std::max(0.0f, distance);
    for (size_t i = 1; i < path.size(); ++i) {
        const glm::vec2 segment = path[i] - path[i - 1];
        const float segment_length = glm::length(segment);
        if (remaining <= segment_length || i + 1 == path.size()) {
            return segment_length > 0.0001f ?
                segment / segment_length : glm::vec2(0.0f, 1.0f);
        }
        remaining -= segment_length;
    }
    return glm::normalize(path.back() - path[path.size() - 2]);
}

std::vector<Wave> MakeWaves() {
    std::vector<Wave> waves;
    auto add = [](Wave& wave, float time, EnemyKind kind) {
        wave.spawns.push_back({time, kind});
    };

    {
        Wave wave;
        for (int i = 0; i < 12; ++i) add(wave, 0.75f * i, EnemyKind::Grunt);
        waves.push_back(std::move(wave));
    }
    {
        Wave wave;
        for (int i = 0; i < 9; ++i) add(wave, 0.55f * i, EnemyKind::Scout);
        for (int i = 0; i < 10; ++i) {
            add(wave, 4.8f + 0.75f * i, EnemyKind::Grunt);
        }
        waves.push_back(std::move(wave));
    }
    {
        Wave wave;
        for (int i = 0; i < 8; ++i) add(wave, 0.75f * i, EnemyKind::Grunt);
        for (int i = 0; i < 4; ++i) add(wave, 2.5f + 1.45f * i, EnemyKind::Siege);
        for (int i = 0; i < 10; ++i) add(wave, 9.2f + 0.48f * i, EnemyKind::Scout);
        waves.push_back(std::move(wave));
    }
    {
        Wave wave;
        for (int i = 0; i < 12; ++i) add(wave, 0.42f * i, EnemyKind::Scout);
        for (int i = 0; i < 14; ++i) add(wave, 4.0f + 0.58f * i, EnemyKind::Grunt);
        for (int i = 0; i < 6; ++i) add(wave, 7.0f + 1.1f * i, EnemyKind::Siege);
        waves.push_back(std::move(wave));
    }
    {
        Wave wave;
        for (int i = 0; i < 20; ++i) {
            add(wave, 0.38f * i, i % 3 == 0 ? EnemyKind::Scout : EnemyKind::Grunt);
        }
        for (int i = 0; i < 9; ++i) add(wave, 6.5f + 0.9f * i, EnemyKind::Siege);
        waves.push_back(std::move(wave));
    }
    return waves;
}

FrameParams MakeCameraFrame(
    const OrbitCameraState& camera, IRenderer* renderer, float time) {
    const float aspect =
        static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
        static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
    const glm::vec3 offset(
        std::sin(camera.yaw) * std::cos(camera.pitch) * camera.distance,
        std::sin(camera.pitch) * camera.distance,
        std::cos(camera.yaw) * std::cos(camera.pitch) * camera.distance);
    const glm::vec3 eye = camera.target + offset;

    FrameParams frame;
    frame.view = glm::lookAtRH(eye, camera.target, glm::vec3(0.0f, 1.0f, 0.0f));
    frame.projection = glm::perspectiveRH_ZO(
        glm::radians(49.0f), aspect, 0.1f, 150.0f);
    frame.view_proj = frame.projection * frame.view;
    frame.camera_pos = eye;
    frame.time = time;
    return frame;
}

bool ScreenToGround(
    GLFWwindow* window, const FrameParams& frame, float ground_y,
    glm::vec3* out_position) {
    int width = 0;
    int height = 0;
    glfwGetWindowSize(window, &width, &height);
    if (width <= 0 || height <= 0) return false;

    double mouse_x = 0.0;
    double mouse_y = 0.0;
    glfwGetCursorPos(window, &mouse_x, &mouse_y);
    const float ndc_x =
        static_cast<float>((mouse_x / static_cast<double>(width)) * 2.0 - 1.0);
    const float ndc_y =
        static_cast<float>(1.0 - (mouse_y / static_cast<double>(height)) * 2.0);

    const glm::mat4 inverse_view_proj = glm::inverse(frame.view_proj);
    glm::vec4 near_world = inverse_view_proj * glm::vec4(ndc_x, ndc_y, 0.0f, 1.0f);
    glm::vec4 far_world = inverse_view_proj * glm::vec4(ndc_x, ndc_y, 1.0f, 1.0f);
    near_world /= std::max(std::abs(near_world.w), 0.0001f);
    far_world /= std::max(std::abs(far_world.w), 0.0001f);

    const glm::vec3 ray_origin = glm::vec3(near_world);
    const glm::vec3 ray_direction =
        glm::normalize(glm::vec3(far_world) - ray_origin);
    if (std::abs(ray_direction.y) < 0.0001f) return false;
    const float t = (ground_y - ray_origin.y) / ray_direction.y;
    if (t < 0.0f) return false;
    *out_position = ray_origin + ray_direction * t;
    return true;
}

}  // namespace

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Game Demo - Tower Defense";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_game_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        SPDLOG_ERROR("Failed to initialize tower defense demo");
        return -1;
    }

    auto* renderer = engine.GetRenderer();
    auto* scene = engine.GetScene();
    auto* input = engine.GetInputSystem();
    auto* glfw_window =
        static_cast<GLFWwindow*>(engine.GetWindow()->GetNativeWindow());
    ResourceManager resources(engine.GetDevice());

    const ShaderHandle vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang"), "main");
    const ShaderHandle fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "pbr.frag.slang"), "main");
    const PipelineHandle pipeline =
        renderer->CreateGraphicsPipeline(vertex, fragment);
    if (pipeline == INVALID_PIPELINE) {
        SPDLOG_ERROR("Failed to create tower defense pipeline");
        return -1;
    }

    auto make_mesh = [&](std::string_view name) {
        auto mesh = resources.CreateProceduralMesh(std::string(name));
        return mesh ? renderer->CreateMesh(mesh->ToMeshData()) : INVALID_MESH;
    };
    MeshSet meshes;
    meshes.cube = make_mesh("cube");
    meshes.sphere = make_mesh("sphere");
    meshes.icosphere = make_mesh("icosphere");
    meshes.capsule = make_mesh("capsule");
    meshes.cylinder = make_mesh("cylinder");
    meshes.cone = make_mesh("cone");
    if (meshes.cube == INVALID_MESH || meshes.sphere == INVALID_MESH ||
        meshes.capsule == INVALID_MESH || meshes.cylinder == INVALID_MESH ||
        meshes.cone == INVALID_MESH) {
        SPDLOG_ERROR("Failed to create procedural meshes for tower defense");
        return -1;
    }

    const std::array<EnemySpec, 3> enemy_specs = {{
        {.name = "Scout",
         .health = 26.0f,
         .speed = 4.7f,
         .reward = 7,
         .life_damage = 1,
         .mesh = meshes.sphere,
         .scale = glm::vec3(0.72f),
         .color = glm::vec4(0.96f, 0.42f, 0.22f, 1.0f)},
        {.name = "Grunt",
         .health = 48.0f,
         .speed = 3.0f,
         .reward = 10,
         .life_damage = 1,
         .mesh = meshes.capsule,
         .scale = glm::vec3(0.72f, 0.64f, 0.72f),
         .color = glm::vec4(0.72f, 0.18f, 0.28f, 1.0f)},
        {.name = "Siege",
         .health = 138.0f,
         .speed = 1.65f,
         .reward = 22,
         .life_damage = 3,
         .mesh = meshes.cube,
         .scale = glm::vec3(1.25f, 0.92f, 1.25f),
         .color = glm::vec4(0.48f, 0.18f, 0.62f, 1.0f)},
    }};

    const std::array<TowerSpec, 3> tower_specs = {{
        {.name = "Bolt Spire",
         .cost = 45,
         .range = 7.2f,
         .damage = 27.0f,
         .fire_interval = 0.52f,
         .projectile_speed = 17.0f,
         .splash_radius = 0.0f,
         .slow_seconds = 0.0f,
         .color = glm::vec4(0.28f, 0.60f, 0.95f, 1.0f)},
        {.name = "Shell Mortar",
         .cost = 70,
         .range = 8.8f,
         .damage = 44.0f,
         .fire_interval = 1.35f,
         .projectile_speed = 10.5f,
         .splash_radius = 2.15f,
         .slow_seconds = 0.0f,
         .color = glm::vec4(0.95f, 0.68f, 0.22f, 1.0f)},
        {.name = "Frost Needle",
         .cost = 60,
         .range = 6.4f,
         .damage = 12.0f,
         .fire_interval = 0.38f,
         .projectile_speed = 14.0f,
         .splash_radius = 0.0f,
         .slow_seconds = 1.25f,
         .color = glm::vec4(0.40f, 0.95f, 0.92f, 1.0f)},
    }};

    const std::vector<glm::vec2> path = {
        {-20.5f, -7.0f}, {-13.5f, -7.0f}, {-13.5f, 5.5f},
        {-5.0f, 5.5f}, {-5.0f, -5.0f}, {3.8f, -5.0f},
        {3.8f, 7.4f}, {12.8f, 7.4f}, {12.8f, -1.2f},
        {20.5f, -1.2f},
    };
    const float total_path_length = PathLength(path);
    const auto waves = MakeWaves();

    AddNode(scene, pipeline, meshes.cube, "ground",
            {0.0f, -0.09f, 0.0f}, {45.0f, 0.12f, 25.0f},
            {0.13f, 0.20f, 0.19f, 1.0f});
    AddNode(scene, pipeline, meshes.cube, "core_platform",
            {21.2f, 0.02f, -1.2f}, {2.8f, 0.22f, 3.2f},
            {0.23f, 0.32f, 0.38f, 1.0f});
    AddNode(scene, pipeline, meshes.icosphere, "core",
            {21.2f, 1.05f, -1.2f}, {1.45f, 1.45f, 1.45f},
            {0.22f, 0.88f, 0.72f, 1.0f}, {0.0f, 0.0f, 0.0f});

    for (size_t i = 1; i < path.size(); ++i) {
        const glm::vec2 a = path[i - 1];
        const glm::vec2 b = path[i];
        const glm::vec2 mid = (a + b) * 0.5f;
        const glm::vec2 segment = b - a;
        const float length = glm::length(segment);
        const float yaw = std::atan2(segment.x, segment.y);
        AddNode(scene, pipeline, meshes.cube,
                "road_segment_" + std::to_string(i),
                {mid.x, 0.015f, mid.y}, {2.2f, 0.09f, length + 0.5f},
                {0.34f, 0.31f, 0.26f, 1.0f}, {0.0f, yaw, 0.0f});
    }

    std::vector<TowerPad> pads = {
        {{-15.7f, -10.5f}}, {{-16.5f, 1.2f}}, {{-9.0f, 8.8f}},
        {{-6.9f, -1.7f}}, {{-1.0f, -8.4f}}, {{6.5f, -2.0f}},
        {{0.5f, 9.8f}}, {{10.7f, 3.5f}}, {{16.7f, -4.6f}},
    };
    for (size_t i = 0; i < pads.size(); ++i) {
        pads[i].node = AddNode(
            scene, pipeline, meshes.cylinder,
            "tower_pad_" + std::to_string(i),
            {pads[i].position.x, 0.07f, pads[i].position.y},
            {1.75f, 0.18f, 1.75f}, {0.20f, 0.26f, 0.27f, 1.0f});
    }

    AmbientLight ambient;
    ambient.color = glm::vec3(0.16f, 0.20f, 0.22f);
    ambient.intensity = 1.0f;
    scene->SetAmbientLight(ambient);

    std::vector<Enemy> enemies;
    std::vector<Tower> towers;
    std::vector<Projectile> projectiles;
    int selected_tower = 0;
    int current_wave = 0;
    int credits = 125;
    int lives = 20;
    int score = 0;
    bool wave_active = false;
    bool paused = false;
    bool victory = false;
    bool defeat = false;
    float wave_time = 0.0f;
    float game_time = 0.0f;
    float time_scale = 1.0f;
    size_t next_spawn = 0;

    auto create_tower = [&](int pad_index, TowerKind kind, bool free) -> bool {
        if (pad_index < 0 || pad_index >= static_cast<int>(pads.size())) {
            return false;
        }
        if (pads[pad_index].tower_index >= 0) return false;
        const auto& spec = tower_specs[static_cast<int>(kind)];
        if (!free && credits < spec.cost) return false;
        if (!free) credits -= spec.cost;

        Tower tower;
        tower.kind = kind;
        tower.position = pads[pad_index].position;
        tower.pad_index = pad_index;
        tower.cooldown = 0.2f;
        tower.base = AddNode(
            scene, pipeline, meshes.cylinder,
            "tower_base_" + std::to_string(towers.size()),
            {tower.position.x, 0.52f, tower.position.y},
            {0.95f, 1.05f, 0.95f}, {0.24f, 0.27f, 0.30f, 1.0f});
        const MeshHandle head_mesh = kind == TowerKind::Mortar ?
            meshes.cone : (kind == TowerKind::Frost ? meshes.icosphere : meshes.cube);
        tower.head = AddNode(
            scene, pipeline, head_mesh,
            "tower_head_" + std::to_string(towers.size()),
            {tower.position.x, 1.35f, tower.position.y},
            kind == TowerKind::Bolt ? glm::vec3(0.62f, 0.42f, 1.0f) :
                glm::vec3(0.82f, 0.82f, 0.82f),
            spec.color);
        pads[pad_index].tower_index = static_cast<int>(towers.size());
        pads[pad_index].node->SetMaterial(
            MakeMaterial(glm::mix(spec.color, glm::vec4(0.18f, 0.20f, 0.20f, 1.0f), 0.45f)));
        towers.push_back(std::move(tower));
        return true;
    };

    auto spawn_enemy = [&](EnemyKind kind) {
        const auto& spec = enemy_specs[static_cast<int>(kind)];
        Enemy enemy;
        enemy.kind = kind;
        enemy.health = spec.health;
        enemy.max_health = spec.health;
        enemy.path_distance = 0.0f;
        const glm::vec2 p = PositionOnPath(path, 0.0f);
        enemy.body = AddNode(
            scene, pipeline, spec.mesh,
            "enemy_" + std::to_string(enemies.size()),
            {p.x, 0.62f, p.y}, spec.scale, spec.color);
        enemy.health_bar = AddNode(
            scene, pipeline, meshes.cube,
            "enemy_health_" + std::to_string(enemies.size()),
            {p.x, 1.45f, p.y}, {0.85f, 0.08f, 0.08f},
            {0.24f, 0.95f, 0.34f, 1.0f});
        enemies.push_back(std::move(enemy));
    };

    auto start_next_wave = [&]() {
        if (wave_active || victory || defeat ||
            current_wave >= static_cast<int>(waves.size())) {
            return;
        }
        wave_active = true;
        wave_time = 0.0f;
        next_spawn = 0;
    };

    auto reset_level = [&]() {
        for (auto& enemy : enemies) {
            if (enemy.body) enemy.body->SetVisible(false);
            if (enemy.health_bar) enemy.health_bar->SetVisible(false);
        }
        for (auto& tower : towers) {
            if (tower.base) tower.base->SetVisible(false);
            if (tower.head) tower.head->SetVisible(false);
        }
        for (auto& projectile : projectiles) {
            if (projectile.node) projectile.node->SetVisible(false);
        }
        enemies.clear();
        towers.clear();
        projectiles.clear();
        for (auto& pad : pads) {
            pad.tower_index = -1;
            pad.node->SetMaterial(MakeMaterial({0.20f, 0.26f, 0.27f, 1.0f}));
        }
        selected_tower = 0;
        current_wave = 0;
        credits = 125;
        lives = 20;
        score = 0;
        wave_active = false;
        paused = false;
        victory = false;
        defeat = false;
        wave_time = 0.0f;
        game_time = 0.0f;
        next_spawn = 0;
        create_tower(1, TowerKind::Bolt, true);
        create_tower(4, TowerKind::Mortar, true);
        create_tower(7, TowerKind::Frost, true);
    };
    reset_level();

    std::array<std::string_view, 3> tower_names = {
        tower_specs[0].name, tower_specs[1].name, tower_specs[2].name};

    engine.SetUICallback([&](GameUI& ui) {
        ui.SetNextWindowPosition(18.0f, 18.0f);
        ui.SetNextWindowSize(330.0f, 0.0f);
        if (ui.BeginWindow("Tower Defense")) {
            ui.TextFormat("Core %d   Credits %d   Score %d", lives, credits, score);
            ui.TextFormat("Wave %d / %d", std::min(current_wave + 1, static_cast<int>(waves.size())),
                          static_cast<int>(waves.size()));
            ui.Combo("Tower", &selected_tower, tower_names);
            const auto& selected = tower_specs[selected_tower];
            ui.TextFormat("%s  cost %d  range %.1f",
                          selected.name.data(), selected.cost, selected.range);
            if (ui.Button(wave_active ? "Wave running" : "Start wave")) {
                start_next_wave();
            }
            if (ui.Button(paused ? "Resume" : "Pause")) {
                paused = !paused;
            }
            if (ui.Button("Reset")) {
                reset_level();
            }
            ui.SliderFloat("Time scale", &time_scale, 0.25f, 3.0f, "%.2f");
            ui.Separator();
            const int alive_count = static_cast<int>(std::count_if(
                enemies.begin(), enemies.end(),
                [](const Enemy& enemy) { return enemy.alive; }));
            ui.TextFormat("Enemies %d   Shots %d", alive_count,
                          static_cast<int>(projectiles.size()));
            if (victory) ui.Text("Victory");
            if (defeat) ui.Text("Defeat");
        }
        ui.EndWindow();
    });

    OrbitCameraState camera;
    bool previous_left_down = false;
    bool rotating_camera = false;
    double last_mouse_x = 0.0;
    double last_mouse_y = 0.0;

    engine.SetRenderCallback([&](float delta_time) {
        if (glfwGetKey(glfw_window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(glfw_window, GLFW_TRUE);
        }

        GameUI* game_ui = engine.GetGameUI();
        const bool keyboard_captured =
            game_ui && game_ui->WantsKeyboardCapture();
        const bool mouse_captured = game_ui && game_ui->WantsMouseCapture();

        if (!keyboard_captured) {
            if (glfwGetKey(glfw_window, GLFW_KEY_1) == GLFW_PRESS) selected_tower = 0;
            if (glfwGetKey(glfw_window, GLFW_KEY_2) == GLFW_PRESS) selected_tower = 1;
            if (glfwGetKey(glfw_window, GLFW_KEY_3) == GLFW_PRESS) selected_tower = 2;
            if (glfwGetKey(glfw_window, GLFW_KEY_SPACE) == GLFW_PRESS) {
                start_next_wave();
            }
        }

        double mouse_x = 0.0;
        double mouse_y = 0.0;
        glfwGetCursorPos(glfw_window, &mouse_x, &mouse_y);
        const bool right_down =
            glfwGetMouseButton(glfw_window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        if (right_down && !mouse_captured) {
            if (!rotating_camera) {
                rotating_camera = true;
                last_mouse_x = mouse_x;
                last_mouse_y = mouse_y;
            } else {
                const float sensitivity = 0.0035f;
                camera.yaw -= static_cast<float>(mouse_x - last_mouse_x) * sensitivity;
                camera.pitch -= static_cast<float>(mouse_y - last_mouse_y) * sensitivity;
                camera.pitch = glm::clamp(
                    camera.pitch, glm::radians(28.0f), glm::radians(70.0f));
                last_mouse_x = mouse_x;
                last_mouse_y = mouse_y;
            }
        } else {
            rotating_camera = false;
        }

        const float scroll = input->GetMouse()->GetScrollDelta().y;
        if (!mouse_captured && std::abs(scroll) > 0.001f) {
            camera.distance =
                glm::clamp(camera.distance - scroll * 1.8f, 18.0f, 48.0f);
        }

        const glm::vec3 camera_forward(
            std::sin(camera.yaw), 0.0f, std::cos(camera.yaw));
        const glm::vec3 camera_right(
            std::cos(camera.yaw), 0.0f, -std::sin(camera.yaw));
        glm::vec3 pan(0.0f);
        if (!keyboard_captured) {
            if (glfwGetKey(glfw_window, GLFW_KEY_W) == GLFW_PRESS) pan -= camera_forward;
            if (glfwGetKey(glfw_window, GLFW_KEY_S) == GLFW_PRESS) pan += camera_forward;
            if (glfwGetKey(glfw_window, GLFW_KEY_A) == GLFW_PRESS) pan -= camera_right;
            if (glfwGetKey(glfw_window, GLFW_KEY_D) == GLFW_PRESS) pan += camera_right;
        }
        if (glm::dot(pan, pan) > 0.0001f) {
            camera.target += glm::normalize(pan) * delta_time * 12.0f;
            camera.target.x = glm::clamp(camera.target.x, -8.0f, 8.0f);
            camera.target.z = glm::clamp(camera.target.z, -5.0f, 5.0f);
        }

        const FrameParams frame =
            MakeCameraFrame(camera, renderer, game_time);

        const bool left_down =
            glfwGetMouseButton(glfw_window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        if (left_down && !previous_left_down && !mouse_captured &&
            !defeat && !victory) {
            glm::vec3 hit;
            if (ScreenToGround(glfw_window, frame, kGroundY, &hit)) {
                int closest_pad = -1;
                float closest_distance = std::numeric_limits<float>::max();
                for (int i = 0; i < static_cast<int>(pads.size()); ++i) {
                    const float distance =
                        glm::length(glm::vec2(hit.x, hit.z) - pads[i].position);
                    if (distance < closest_distance) {
                        closest_distance = distance;
                        closest_pad = i;
                    }
                }
                if (closest_pad >= 0 && closest_distance < 1.55f) {
                    create_tower(
                        closest_pad, static_cast<TowerKind>(selected_tower), false);
                }
            }
        }
        previous_left_down = left_down;

        const float step =
            (paused || defeat || victory) ? 0.0f :
            std::min(delta_time * time_scale, 0.08f);
        game_time += step;

        if (wave_active && current_wave < static_cast<int>(waves.size())) {
            wave_time += step;
            const Wave& wave = waves[current_wave];
            while (next_spawn < wave.spawns.size() &&
                   wave.spawns[next_spawn].time <= wave_time) {
                spawn_enemy(wave.spawns[next_spawn].kind);
                ++next_spawn;
            }
        }

        for (auto& enemy : enemies) {
            if (!enemy.alive) continue;
            const auto& spec = enemy_specs[static_cast<int>(enemy.kind)];
            const float slow_multiplier = enemy.slow_timer > 0.0f ? 0.48f : 1.0f;
            enemy.slow_timer = std::max(0.0f, enemy.slow_timer - step);
            enemy.path_distance += spec.speed * slow_multiplier * step;
            if (enemy.path_distance >= total_path_length) {
                enemy.alive = false;
                enemy.reached_core = true;
                lives -= spec.life_damage;
                if (enemy.body) enemy.body->SetVisible(false);
                if (enemy.health_bar) enemy.health_bar->SetVisible(false);
                continue;
            }

            const glm::vec2 p = PositionOnPath(path, enemy.path_distance);
            const glm::vec2 dir = DirectionOnPath(path, enemy.path_distance);
            const float yaw = std::atan2(dir.x, dir.y);
            enemy.body->GetTransform().SetPosition({p.x, 0.62f, p.y});
            enemy.body->GetTransform().SetRotation({0.0f, yaw, 0.0f});
            const float health_ratio =
                glm::clamp(enemy.health / enemy.max_health, 0.0f, 1.0f);
            enemy.health_bar->GetTransform().SetPosition({p.x, 1.45f, p.y});
            enemy.health_bar->GetTransform().SetScale(
                {0.90f * health_ratio, 0.08f, 0.08f});
            enemy.health_bar->SetMaterial(
                MakeMaterial(glm::mix(
                    glm::vec4(0.96f, 0.18f, 0.12f, 1.0f),
                    glm::vec4(0.24f, 0.95f, 0.34f, 1.0f),
                    health_ratio)));
        }

        for (auto& tower : towers) {
            const auto& spec = tower_specs[static_cast<int>(tower.kind)];
            tower.cooldown = std::max(0.0f, tower.cooldown - step);

            int target_index = -1;
            float target_distance = spec.range;
            float target_progress = -1.0f;
            for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
                const Enemy& enemy = enemies[i];
                if (!enemy.alive) continue;
                const glm::vec2 enemy_pos =
                    PositionOnPath(path, enemy.path_distance);
                const float distance =
                    glm::length(enemy_pos - tower.position);
                if (distance <= spec.range && enemy.path_distance > target_progress) {
                    target_progress = enemy.path_distance;
                    target_distance = distance;
                    target_index = i;
                }
            }

            if (target_index >= 0) {
                const glm::vec2 enemy_pos =
                    PositionOnPath(path, enemies[target_index].path_distance);
                const glm::vec2 aim = enemy_pos - tower.position;
                if (glm::dot(aim, aim) > 0.0001f) {
                    tower.head->GetTransform().SetRotation(
                        {0.0f, std::atan2(aim.x, aim.y), 0.0f});
                }
            }

            if (target_index >= 0 && tower.cooldown <= 0.0f) {
                const glm::vec2 enemy_pos =
                    PositionOnPath(path, enemies[target_index].path_distance);
                const glm::vec3 start(tower.position.x, 1.55f, tower.position.y);
                const glm::vec3 impact(enemy_pos.x, 0.68f, enemy_pos.y);
                const float distance = glm::length(impact - start);
                Projectile projectile;
                projectile.position = start;
                projectile.impact_position = impact;
                projectile.velocity =
                    distance > 0.0001f ?
                    (impact - start) / distance * spec.projectile_speed :
                    glm::vec3(0.0f);
                projectile.time_to_impact =
                    distance / std::max(spec.projectile_speed, 0.001f);
                projectile.damage = spec.damage;
                projectile.splash_radius = spec.splash_radius;
                projectile.slow_seconds = spec.slow_seconds;
                projectile.target_index = static_cast<size_t>(target_index);
                projectile.node = AddNode(
                    scene, pipeline,
                    tower.kind == TowerKind::Mortar ? meshes.sphere : meshes.icosphere,
                    "projectile_" + std::to_string(projectiles.size()),
                    start,
                    tower.kind == TowerKind::Mortar ?
                        glm::vec3(0.28f) : glm::vec3(0.18f),
                    spec.color);
                projectiles.push_back(std::move(projectile));
                tower.cooldown = spec.fire_interval;
            }
            (void)target_distance;
        }

        for (auto& projectile : projectiles) {
            if (!projectile.active) continue;
            projectile.time_to_impact -= step;
            projectile.position += projectile.velocity * step;
            projectile.node->GetTransform().SetPosition(projectile.position);
            if (projectile.time_to_impact > 0.0f) continue;

            projectile.active = false;
            projectile.node->SetVisible(false);
            const glm::vec2 impact(projectile.impact_position.x,
                                   projectile.impact_position.z);
            if (projectile.splash_radius > 0.001f) {
                for (auto& enemy : enemies) {
                    if (!enemy.alive) continue;
                    const glm::vec2 enemy_pos =
                        PositionOnPath(path, enemy.path_distance);
                    if (glm::length(enemy_pos - impact) <= projectile.splash_radius) {
                        enemy.health -= projectile.damage;
                        enemy.slow_timer =
                            std::max(enemy.slow_timer, projectile.slow_seconds);
                    }
                }
            } else if (projectile.target_index < enemies.size() &&
                       enemies[projectile.target_index].alive) {
                Enemy& enemy = enemies[projectile.target_index];
                enemy.health -= projectile.damage;
                enemy.slow_timer =
                    std::max(enemy.slow_timer, projectile.slow_seconds);
            }
        }

        for (auto& enemy : enemies) {
            if (!enemy.alive || enemy.reached_core || enemy.health > 0.0f) {
                continue;
            }
            const auto& spec = enemy_specs[static_cast<int>(enemy.kind)];
            enemy.alive = false;
            credits += spec.reward;
            score += spec.reward * 10;
            if (enemy.body) enemy.body->SetVisible(false);
            if (enemy.health_bar) enemy.health_bar->SetVisible(false);
        }

        const bool any_alive = std::any_of(
            enemies.begin(), enemies.end(),
            [](const Enemy& enemy) { return enemy.alive; });
        if (wave_active && current_wave < static_cast<int>(waves.size()) &&
            next_spawn >= waves[current_wave].spawns.size() && !any_alive) {
            wave_active = false;
            ++current_wave;
            credits += 35 + current_wave * 10;
            if (current_wave >= static_cast<int>(waves.size())) {
                victory = true;
            }
        }
        if (lives <= 0) {
            lives = 0;
            defeat = true;
        }

        scene->SetFrameParams(frame);
        scene->SetRenderView({frame});
        scene->ClearDirectionalLights();
        scene->ClearLocalLights();
        DirectionalLight sun;
        sun.direction = glm::normalize(glm::vec3(0.55f, 0.90f, 0.40f));
        sun.color = glm::vec3(1.0f, 0.93f, 0.78f);
        sun.intensity = 4.6f;
        scene->AddDirectionalLight(sun);
    });

    engine.Run();
    return 0;
}
