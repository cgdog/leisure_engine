
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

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
    Vec3 scale = Vec3(1.0f);
    Vec4 color = Vec4(1.0f);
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
    Vec4 color = Vec4(1.0f);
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
    SceneNodeHandle body;
    SceneNodeHandle health_bar;
};

struct Tower {
    TowerKind kind = TowerKind::Bolt;
    Vec2 position = Vec2(0.0f);
    float cooldown = 0.0f;
    int pad_index = -1;
    SceneNodeHandle base;
    SceneNodeHandle head;
};

struct Projectile {
    Vec3 position = Vec3(0.0f);
    Vec3 velocity = Vec3(0.0f);
    Vec3 impact_position = Vec3(0.0f);
    float time_to_impact = 0.0f;
    float damage = 0.0f;
    float splash_radius = 0.0f;
    float slow_seconds = 0.0f;
    size_t target_index = 0;
    bool active = true;
    SceneNodeHandle node;
};

struct TowerPad {
    Vec2 position = Vec2(0.0f);
    int tower_index = -1;
    SceneNodeHandle node;
};

struct OrbitCameraState {
    Vec3 target = Vec3(0.0f);
    float yaw = Radians(42.0f);
    float pitch = Radians(52.0f);
    float distance = 31.0f;
};

struct CameraView {
    Mat4 view_projection = Mat4(1.0f);
    Vec3 position = Vec3(0.0f);
};

Material MakeMaterial(
    const Vec4& color, float roughness = 0.64f,
    float metallic = 0.0f) {
    PBRMaterialDesc desc;
    desc.base_color_factor = color;
    desc.roughness_factor = roughness;
    desc.metallic_factor = metallic;
    return CreatePBRMaterial(desc);
}

SceneNode* AddNode(
    Scene* scene, RenderAssetManager* assets, ShaderHandle pipeline,
    MeshHandle mesh,
    std::string name, const Vec3& position, const Vec3& scale,
    const Vec4& color,
    const Vec3& rotation = Vec3(0.0f)) {
    auto node = scene->CreateNodeForSetup(name);
    node->SetMesh(mesh);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetScale(scale);
    node->GetTransform().SetRotation(rotation);
    Material material = MakeMaterial(color);
    material.SetShader(pipeline);
    node->SetMaterialHandle(assets->CreateMaterialHandle(material));
    return node;
}

SceneNodeHandle AddNodeHandle(
    Scene* scene, RenderAssetManager* assets, ShaderHandle pipeline,
    MeshHandle mesh,
    std::string name, const Vec3& position, const Vec3& scale,
    const Vec4& color,
    const Vec3& rotation = Vec3(0.0f)) {
    const SceneNodeHandle handle = scene->CreateNode(name);
    SceneNode* node = scene->GetNode(handle);
    if (!node) {
        return SceneNodeHandle{};
    }
    node->SetMesh(mesh);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetScale(scale);
    node->GetTransform().SetRotation(rotation);
    Material material = MakeMaterial(color);
    material.SetShader(pipeline);
    node->SetMaterialHandle(assets->CreateMaterialHandle(material));
    return handle;
}

float Distance2D(const Vec2& a, const Vec2& b) {
    return Length(a - b);
}

float PathLength(const std::vector<Vec2>& path) {
    float length = 0.0f;
    for (size_t i = 1; i < path.size(); ++i) {
        length += Distance2D(path[i - 1], path[i]);
    }
    return length;
}

Vec2 PositionOnPath(const std::vector<Vec2>& path, float distance) {
    if (path.empty()) return Vec2(0.0f);
    float remaining = std::max(0.0f, distance);
    for (size_t i = 1; i < path.size(); ++i) {
        const float segment_length = Distance2D(path[i - 1], path[i]);
        if (remaining <= segment_length) {
            const float t =
                segment_length > 0.0001f ? remaining / segment_length : 0.0f;
            return Mix(path[i - 1], path[i], t);
        }
        remaining -= segment_length;
    }
    return path.back();
}

Vec2 DirectionOnPath(const std::vector<Vec2>& path, float distance) {
    if (path.size() < 2) return Vec2(0.0f, 1.0f);
    float remaining = std::max(0.0f, distance);
    for (size_t i = 1; i < path.size(); ++i) {
        const Vec2 segment = path[i] - path[i - 1];
        const float segment_length = Length(segment);
        if (remaining <= segment_length || i + 1 == path.size()) {
            return segment_length > 0.0001f ?
                segment / segment_length : Vec2(0.0f, 1.0f);
        }
        remaining -= segment_length;
    }
    return Normalize(path.back() - path[path.size() - 2]);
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

CameraView MakeCameraView(
    const OrbitCameraState& camera, IRenderer* renderer, float time) {
    const float aspect =
        static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
        static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
    const Vec3 offset(
        std::sin(camera.yaw) * std::cos(camera.pitch) * camera.distance,
        std::sin(camera.pitch) * camera.distance,
        std::cos(camera.yaw) * std::cos(camera.pitch) * camera.distance);
    const Vec3 eye = camera.target + offset;

    const Mat4 view =
        LookAtRH(eye, camera.target, Vec3(0.0f, 1.0f, 0.0f));
    const Mat4 projection = PerspectiveRH_ZO(
        Radians(49.0f), aspect, 0.1f, 150.0f);
    (void)time;
    return {projection * view, eye};
}

bool ScreenToGround(
    const IWindow* window, const IMouseDevice* mouse,
    const Mat4& view_projection, float ground_y, Vec3* out_position) {
    const int width = window->GetContentWidth();
    const int height = window->GetContentHeight();
    if (width <= 0 || height <= 0) return false;

    const Vec2 mouse_position = mouse->GetPosition();
    const float ndc_x =
        (mouse_position.x / static_cast<float>(width)) * 2.0f - 1.0f;
    const float ndc_y =
        1.0f - (mouse_position.y / static_cast<float>(height)) * 2.0f;

    const Mat4 inverse_view_proj = Inverse(view_projection);
    Vec4 near_world = inverse_view_proj * Vec4(ndc_x, ndc_y, 0.0f, 1.0f);
    Vec4 far_world = inverse_view_proj * Vec4(ndc_x, ndc_y, 1.0f, 1.0f);
    near_world /= std::max(std::abs(near_world.w), 0.0001f);
    far_world /= std::max(std::abs(far_world.w), 0.0001f);

    const Vec3 ray_origin = Vec3(near_world);
    const Vec3 ray_direction =
        Normalize(Vec3(far_world) - ray_origin);
    if (std::abs(ray_direction.y) < 0.0001f) return false;
    const float t = (ground_y - ray_origin.y) / ray_direction.y;
    if (t < 0.0f) return false;
    *out_position = ray_origin + ray_direction * t;
    return true;
}

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Game Demo - Tower Defense";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize tower defense demo");
        return -1;
    }

    auto* renderer = engine.GetRenderer();
    auto* assets = engine.GetRenderAssets();
    auto* scene = engine.GetScene();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();

    auto pipeline = assets->LoadShader("engine://shaders/pbr.leshader");
    if (pipeline == INVALID_SHADER) {
        LOG_ERROR("Failed to create tower defense pipeline");
        return -1;
    }

    auto make_mesh = [&](std::string_view name) {
        return assets->CreateProceduralMesh(std::string(name));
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
        LOG_ERROR("Failed to create procedural meshes for tower defense");
        return -1;
    }

    const std::array<EnemySpec, 3> enemy_specs = {{
        {.name = "Scout",
         .health = 26.0f,
         .speed = 4.7f,
         .reward = 7,
         .life_damage = 1,
         .mesh = meshes.sphere,
         .scale = Vec3(0.72f),
         .color = Vec4(0.96f, 0.42f, 0.22f, 1.0f)},
        {.name = "Grunt",
         .health = 48.0f,
         .speed = 3.0f,
         .reward = 10,
         .life_damage = 1,
         .mesh = meshes.capsule,
         .scale = Vec3(0.72f, 0.64f, 0.72f),
         .color = Vec4(0.72f, 0.18f, 0.28f, 1.0f)},
        {.name = "Siege",
         .health = 138.0f,
         .speed = 1.65f,
         .reward = 22,
         .life_damage = 3,
         .mesh = meshes.cube,
         .scale = Vec3(1.25f, 0.92f, 1.25f),
         .color = Vec4(0.48f, 0.18f, 0.62f, 1.0f)},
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
         .color = Vec4(0.28f, 0.60f, 0.95f, 1.0f)},
        {.name = "Shell Mortar",
         .cost = 70,
         .range = 8.8f,
         .damage = 44.0f,
         .fire_interval = 1.35f,
         .projectile_speed = 10.5f,
         .splash_radius = 2.15f,
         .slow_seconds = 0.0f,
         .color = Vec4(0.95f, 0.68f, 0.22f, 1.0f)},
        {.name = "Frost Needle",
         .cost = 60,
         .range = 6.4f,
         .damage = 12.0f,
         .fire_interval = 0.38f,
         .projectile_speed = 14.0f,
         .splash_radius = 0.0f,
         .slow_seconds = 1.25f,
         .color = Vec4(0.40f, 0.95f, 0.92f, 1.0f)},
    }};

    const std::vector<Vec2> path = {
        {-20.5f, -7.0f}, {-13.5f, -7.0f}, {-13.5f, 5.5f},
        {-5.0f, 5.5f}, {-5.0f, -5.0f}, {3.8f, -5.0f},
        {3.8f, 7.4f}, {12.8f, 7.4f}, {12.8f, -1.2f},
        {20.5f, -1.2f},
    };
    const float total_path_length = PathLength(path);
    const auto waves = MakeWaves();

    AddNode(scene, assets, pipeline, meshes.cube, "ground",
            {0.0f, -0.09f, 0.0f}, {45.0f, 0.12f, 25.0f},
            {0.13f, 0.20f, 0.19f, 1.0f});
    AddNode(scene, assets, pipeline, meshes.cube, "core_platform",
            {21.2f, 0.02f, -1.2f}, {2.8f, 0.22f, 3.2f},
            {0.23f, 0.32f, 0.38f, 1.0f});
    AddNode(scene, assets, pipeline, meshes.icosphere, "core",
            {21.2f, 1.05f, -1.2f}, {1.45f, 1.45f, 1.45f},
            {0.22f, 0.88f, 0.72f, 1.0f}, {0.0f, 0.0f, 0.0f});

    for (size_t i = 1; i < path.size(); ++i) {
        const Vec2 a = path[i - 1];
        const Vec2 b = path[i];
        const Vec2 mid = (a + b) * 0.5f;
        const Vec2 segment = b - a;
        const float length = Length(segment);
        const float yaw = std::atan2(segment.x, segment.y);
        AddNode(scene, assets, pipeline, meshes.cube,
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
        pads[i].node = AddNodeHandle(
            scene, assets, pipeline, meshes.cylinder,
            "tower_pad_" + std::to_string(i),
            {pads[i].position.x, 0.07f, pads[i].position.y},
            {1.75f, 0.18f, 1.75f}, {0.20f, 0.26f, 0.27f, 1.0f});
    }

    auto* ambient_light =
        scene->CreateLightForSetup(
            "ambient_light", LightComponentType::Ambient);
    ambient_light->SetColor(Vec3(0.16f, 0.20f, 0.22f));
    ambient_light->SetIntensity(1.0f);
    const SceneNodeHandle sun_light_handle =
        scene->CreateLight("sun_light", LightComponentType::Directional);
    if (LightComponent* sun_light = scene->GetLight(sun_light_handle)) {
        sun_light->SetColor(Vec3(1.0f, 0.93f, 0.78f));
        sun_light->SetIntensity(4.6f);
    } else {
        return -1;
    }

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
        tower.base = AddNodeHandle(
            scene, assets, pipeline, meshes.cylinder,
            "tower_base_" + std::to_string(towers.size()),
            {tower.position.x, 0.52f, tower.position.y},
            {0.95f, 1.05f, 0.95f}, {0.24f, 0.27f, 0.30f, 1.0f});
        const MeshHandle head_mesh = kind == TowerKind::Mortar ?
            meshes.cone : (kind == TowerKind::Frost ? meshes.icosphere : meshes.cube);
        tower.head = AddNodeHandle(
            scene, assets, pipeline, head_mesh,
            "tower_head_" + std::to_string(towers.size()),
            {tower.position.x, 1.35f, tower.position.y},
            kind == TowerKind::Bolt ? Vec3(0.62f, 0.42f, 1.0f) :
                Vec3(0.82f, 0.82f, 0.82f),
            spec.color);
        pads[pad_index].tower_index = static_cast<int>(towers.size());
        if (SceneNode* pad_node = scene->GetNode(pads[pad_index].node)) {
            if (MaterialParameters* overrides =
                    pad_node->GetMaterialOverrides()) {
                overrides->SetVector4("baseColorFactor", Mix(
                    spec.color, Vec4(0.18f, 0.20f, 0.20f, 1.0f),
                    0.45f));
            }
        }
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
        const Vec2 p = PositionOnPath(path, 0.0f);
        enemy.body = AddNodeHandle(
            scene, assets, pipeline, spec.mesh,
            "enemy_" + std::to_string(enemies.size()),
            {p.x, 0.62f, p.y}, spec.scale, spec.color);
        enemy.health_bar = AddNodeHandle(
            scene, assets, pipeline, meshes.cube,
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
            if (SceneNode* body = scene->GetNode(enemy.body)) {
                body->SetVisible(false);
            }
            if (SceneNode* health_bar = scene->GetNode(enemy.health_bar)) {
                health_bar->SetVisible(false);
            }
        }
        for (auto& tower : towers) {
            if (SceneNode* base = scene->GetNode(tower.base)) {
                base->SetVisible(false);
            }
            if (SceneNode* head = scene->GetNode(tower.head)) {
                head->SetVisible(false);
            }
        }
        for (auto& projectile : projectiles) {
            if (SceneNode* node = scene->GetNode(projectile.node)) {
                node->SetVisible(false);
            }
        }
        enemies.clear();
        towers.clear();
        projectiles.clear();
        for (auto& pad : pads) {
            pad.tower_index = -1;
            if (SceneNode* pad_node = scene->GetNode(pad.node)) {
                if (MaterialParameters* overrides =
                        pad_node->GetMaterialOverrides()) {
                    overrides->SetVector4(
                        "baseColorFactor",
                        {0.20f, 0.26f, 0.27f, 1.0f});
                }
            }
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

    engine.SetToolUICallback([&](ToolUI& ui) {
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
    Vec2 last_mouse_position(0.0f);

    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        const IKeyboardDevice* keyboard = input->GetKeyboard();
        const IMouseDevice* mouse = input->GetMouse();
        if (keyboard->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
        }

        if (keyboard->IsKeyDown(KeyCode::Number1)) selected_tower = 0;
        if (keyboard->IsKeyDown(KeyCode::Number2)) selected_tower = 1;
        if (keyboard->IsKeyDown(KeyCode::Number3)) selected_tower = 2;
        if (keyboard->IsKeyDown(KeyCode::Space)) {
            start_next_wave();
        }

        const Vec2 mouse_position = mouse->GetPosition();
        const bool right_down = mouse->IsButtonDown(MouseButton::Right);
        if (right_down) {
            if (!rotating_camera) {
                rotating_camera = true;
                last_mouse_position = mouse_position;
            } else {
                const float sensitivity = 0.0035f;
                const Vec2 delta = mouse_position - last_mouse_position;
                camera.yaw -= delta.x * sensitivity;
                camera.pitch -= delta.y * sensitivity;
                camera.pitch = Clamp(
                    camera.pitch, Radians(28.0f), Radians(70.0f));
                last_mouse_position = mouse_position;
            }
        } else {
            rotating_camera = false;
        }

        const float scroll = mouse->GetScrollDelta().y;
        if (std::abs(scroll) > 0.001f) {
            camera.distance =
                Clamp(camera.distance - scroll * 1.8f, 18.0f, 48.0f);
        }

        const Vec3 camera_forward(
            std::sin(camera.yaw), 0.0f, std::cos(camera.yaw));
        const Vec3 camera_right(
            std::cos(camera.yaw), 0.0f, -std::sin(camera.yaw));
        Vec3 pan(0.0f);
        if (keyboard->IsKeyDown(KeyCode::W)) pan -= camera_forward;
        if (keyboard->IsKeyDown(KeyCode::S)) pan += camera_forward;
        if (keyboard->IsKeyDown(KeyCode::A)) pan -= camera_right;
        if (keyboard->IsKeyDown(KeyCode::D)) pan += camera_right;
        if (Dot(pan, pan) > 0.0001f) {
            camera.target += Normalize(pan) * delta_time * 12.0f;
            camera.target.x = Clamp(camera.target.x, -8.0f, 8.0f);
            camera.target.z = Clamp(camera.target.z, -5.0f, 5.0f);
        }

        const CameraView camera_view =
            MakeCameraView(camera, renderer, game_time);

        const bool left_down = mouse->IsButtonDown(MouseButton::Left);
        if (left_down && !previous_left_down && !defeat && !victory) {
            Vec3 hit;
            if (ScreenToGround(
                    window, mouse, camera_view.view_projection, kGroundY,
                    &hit)) {
                int closest_pad = -1;
                float closest_distance = std::numeric_limits<float>::max();
                for (int i = 0; i < static_cast<int>(pads.size()); ++i) {
                    const float distance =
                        Length(Vec2(hit.x, hit.z) - pads[i].position);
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
                if (SceneNode* body = scene->GetNode(enemy.body)) {
                    body->SetVisible(false);
                }
                if (SceneNode* health_bar =
                        scene->GetNode(enemy.health_bar)) {
                    health_bar->SetVisible(false);
                }
                continue;
            }

            const Vec2 p = PositionOnPath(path, enemy.path_distance);
            const Vec2 dir = DirectionOnPath(path, enemy.path_distance);
            const float yaw = std::atan2(dir.x, dir.y);
            SceneNode* body = scene->GetNode(enemy.body);
            SceneNode* health_bar = scene->GetNode(enemy.health_bar);
            if (!body || !health_bar) {
                continue;
            }
            body->GetTransform().SetPosition({p.x, 0.62f, p.y});
            body->GetTransform().SetRotation({0.0f, yaw, 0.0f});
            const float health_ratio =
                Clamp(enemy.health / enemy.max_health, 0.0f, 1.0f);
            health_bar->GetTransform().SetPosition({p.x, 1.45f, p.y});
            health_bar->GetTransform().SetScale(
                {0.90f * health_ratio, 0.08f, 0.08f});
            if (MaterialParameters* overrides =
                    health_bar->GetMaterialOverrides()) {
                overrides->SetVector4("baseColorFactor", Mix(
                    Vec4(0.96f, 0.18f, 0.12f, 1.0f),
                    Vec4(0.24f, 0.95f, 0.34f, 1.0f),
                    health_ratio));
            }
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
                const Vec2 enemy_pos =
                    PositionOnPath(path, enemy.path_distance);
                const float distance =
                    Length(enemy_pos - tower.position);
                if (distance <= spec.range && enemy.path_distance > target_progress) {
                    target_progress = enemy.path_distance;
                    target_distance = distance;
                    target_index = i;
                }
            }

            if (target_index >= 0) {
                const Vec2 enemy_pos =
                    PositionOnPath(path, enemies[target_index].path_distance);
                const Vec2 aim = enemy_pos - tower.position;
                if (Dot(aim, aim) > 0.0001f) {
                    if (SceneNode* head = scene->GetNode(tower.head)) {
                        head->GetTransform().SetRotation(
                            {0.0f, std::atan2(aim.x, aim.y), 0.0f});
                    }
                }
            }

            if (target_index >= 0 && tower.cooldown <= 0.0f) {
                const Vec2 enemy_pos =
                    PositionOnPath(path, enemies[target_index].path_distance);
                const Vec3 start(tower.position.x, 1.55f, tower.position.y);
                const Vec3 impact(enemy_pos.x, 0.68f, enemy_pos.y);
                const float distance = Length(impact - start);
                Projectile projectile;
                projectile.position = start;
                projectile.impact_position = impact;
                projectile.velocity =
                    distance > 0.0001f ?
                    (impact - start) / distance * spec.projectile_speed :
                    Vec3(0.0f);
                projectile.time_to_impact =
                    distance / std::max(spec.projectile_speed, 0.001f);
                projectile.damage = spec.damage;
                projectile.splash_radius = spec.splash_radius;
                projectile.slow_seconds = spec.slow_seconds;
                projectile.target_index = static_cast<size_t>(target_index);
                projectile.node = AddNodeHandle(
                    scene, assets, pipeline,
                    tower.kind == TowerKind::Mortar ? meshes.sphere : meshes.icosphere,
                    "projectile_" + std::to_string(projectiles.size()),
                    start,
                    tower.kind == TowerKind::Mortar ?
                        Vec3(0.28f) : Vec3(0.18f),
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
            SceneNode* projectile_node = scene->GetNode(projectile.node);
            if (!projectile_node) {
                projectile.active = false;
                continue;
            }
            projectile_node->GetTransform().SetPosition(projectile.position);
            if (projectile.time_to_impact > 0.0f) continue;

            projectile.active = false;
            projectile_node->SetVisible(false);
            const Vec2 impact(projectile.impact_position.x,
                                   projectile.impact_position.z);
            if (projectile.splash_radius > 0.001f) {
                for (auto& enemy : enemies) {
                    if (!enemy.alive) continue;
                    const Vec2 enemy_pos =
                        PositionOnPath(path, enemy.path_distance);
                    if (Length(enemy_pos - impact) <= projectile.splash_radius) {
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
            if (SceneNode* body = scene->GetNode(enemy.body)) {
                body->SetVisible(false);
            }
            if (SceneNode* health_bar = scene->GetNode(enemy.health_bar)) {
                health_bar->SetVisible(false);
            }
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

        scene->SetRenderView(
            camera_view.view_projection, camera_view.position, game_time);
        if (LightComponent* sun_light = scene->GetLight(sun_light_handle)) {
            sun_light->SetDirection(Vec3(0.55f, 0.90f, 0.40f));
        }
    });

    engine.Run();
    return 0;
}
