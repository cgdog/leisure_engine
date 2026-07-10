
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/terrain/terrain.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <queue>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

using namespace leisure;

namespace {

constexpr int kMapSize = 64;
constexpr float kCellSize = 1.0f;
constexpr int kMaxBuildings = 20;
constexpr float kScenarioMinutes = 45.0f;

enum class ResourceKind {
    Water = 0,
    Food,
    Stone,
    Scrap,
    Power,
    Parts,
    Count,
};

enum class BuildingType {
    Command = 0,
    WaterHarvester,
    Greenhouse,
    Quarry,
    Scrapper,
    SolarArray,
    Workshop,
    Habitat,
    Beacon,
};

enum class BuildOption {
    Road = 0,
    WaterHarvester,
    Greenhouse,
    Quarry,
    Scrapper,
    SolarArray,
    Workshop,
    Habitat,
    Beacon,
    Count,
};

constexpr size_t kResourceCount =
    static_cast<size_t>(ResourceKind::Count);

using ResourceBundle = std::array<float, kResourceCount>;

struct MeshSet {
    MeshHandle cube = INVALID_MESH;
    MeshHandle sphere = INVALID_MESH;
    MeshHandle icosphere = INVALID_MESH;
    MeshHandle capsule = INVALID_MESH;
    MeshHandle cylinder = INVALID_MESH;
    MeshHandle cone = INVALID_MESH;
};

struct Cell {
    float height = 0.0f;
    float fertility = 0.0f;
    float ore = 0.0f;
    float ruins = 0.0f;
    bool island = false;
    bool road = false;
    bool road_connected = false;
    int building = -1;
    SceneNodeHandle road_node;
};

struct Building {
    BuildingType type = BuildingType::Command;
    int x = 0;
    int z = 0;
    float efficiency = 1.0f;
    bool connected = false;
    SceneNodeHandle base;
    SceneNodeHandle top;
};

struct BuildOptionSpec {
    std::string_view name;
    bool is_road = false;
    BuildingType building = BuildingType::Command;
    ResourceBundle cost = {};
    Vec4 color = Vec4(1.0f);
};

struct OrbitCameraState {
    Vec3 target = Vec3(0.0f);
    float yaw = Radians(46.0f);
    float pitch = Radians(56.0f);
    float distance = 42.0f;
};

struct CameraView {
    Mat4 view_projection = Mat4(1.0f);
    Vec3 position = Vec3(0.0f);
};

size_t ResourceIndex(ResourceKind kind) {
    return static_cast<size_t>(kind);
}

ResourceBundle Bundle(
    float water, float food, float stone, float scrap, float power,
    float parts) {
    return {water, food, stone, scrap, power, parts};
}

ResourceBundle EmptyBundle() {
    return Bundle(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
}

int CellIndex(int x, int z) {
    return z * kMapSize + x;
}

bool InBounds(int x, int z) {
    return x >= 0 && x < kMapSize && z >= 0 && z < kMapSize;
}

Vec2 CellToWorld(int x, int z) {
    return {
        (static_cast<float>(x) + 0.5f - kMapSize * 0.5f) * kCellSize,
        (static_cast<float>(z) + 0.5f - kMapSize * 0.5f) * kCellSize};
}

bool WorldToCell(const Vec3& world, int* out_x, int* out_z) {
    const int x = static_cast<int>(
        std::floor(world.x / kCellSize + kMapSize * 0.5f));
    const int z = static_cast<int>(
        std::floor(world.z / kCellSize + kMapSize * 0.5f));
    if (!InBounds(x, z)) return false;
    *out_x = x;
    *out_z = z;
    return true;
}

float HashNoise(float x, float z) {
    return std::sin(x * 12.9898f + z * 78.233f) * 43758.5453f -
        std::floor(std::sin(x * 12.9898f + z * 78.233f) * 43758.5453f);
}

float SmoothNoise(float x, float z) {
    const float n0 = HashNoise(std::floor(x), std::floor(z));
    const float n1 = HashNoise(std::floor(x) + 1.0f, std::floor(z));
    const float n2 = HashNoise(std::floor(x), std::floor(z) + 1.0f);
    const float n3 = HashNoise(std::floor(x) + 1.0f, std::floor(z) + 1.0f);
    const float fx = x - std::floor(x);
    const float fz = z - std::floor(z);
    const float sx = fx * fx * (3.0f - 2.0f * fx);
    const float sz = fz * fz * (3.0f - 2.0f * fz);
    return Mix(Mix(n0, n1, sx), Mix(n2, n3, sx), sz);
}

float IslandRadial(float x, float z) {
    const float nx = x / 29.0f;
    const float nz = z / 25.0f;
    const float wobble =
        std::sin(x * 0.22f + z * 0.11f) * 0.035f +
        std::cos(z * 0.18f - x * 0.07f) * 0.025f;
    return std::sqrt(nx * nx + nz * nz) + wobble;
}

float IslandHeight(float x, float z) {
    const float radial = IslandRadial(x, z);
    const float shelf = Clamp(1.0f - radial, 0.0f, 1.0f);
    const float rolling =
        std::sin(x * 0.18f) * 0.32f +
        std::cos(z * 0.16f) * 0.28f +
        (SmoothNoise(x * 0.10f + 10.0f, z * 0.10f - 4.0f) - 0.5f) * 0.9f;
    if (radial > 1.02f) {
        return -5.2f - (radial - 1.02f) * 9.0f + rolling * 0.25f;
    }
    return 0.25f + shelf * 4.4f + rolling;
}

Material MakeMaterial(
    const Vec4& color, float roughness = 0.72f,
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

Material MakeTerrainMaterial() {
    return CreatePBRMaterial(Vec4(0.72f, 0.82f, 0.68f, 1.0f), 0.84f);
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
        Radians(50.0f), aspect, 0.1f, 180.0f);
    (void)time;
    return {projection * view, eye};
}

bool ScreenToPlane(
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
    config.window_title = "Leisure Engine - Game Demo - Island Outpost";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize island outpost demo");
        return -1;
    }

    auto* renderer = engine.GetRenderer();
    auto* assets = engine.GetRenderAssets();
    auto* scene = engine.GetScene();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();

    auto pipeline = assets->LoadShader("engine://shaders/pbr.leshader");
    if (pipeline == INVALID_SHADER) {
        LOG_ERROR("Failed to create island outpost pipeline");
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
        meshes.icosphere == INVALID_MESH || meshes.cylinder == INVALID_MESH ||
        meshes.cone == INVALID_MESH) {
        LOG_ERROR("Failed to create island outpost meshes");
        return -1;
    }

    TerrainDesc terrain_desc;
    terrain_desc.size = Vec2(kMapSize * kCellSize);
    terrain_desc.component_count_x = 4;
    terrain_desc.component_count_z = 4;
    terrain_desc.quads_per_component = 16;
    terrain_desc.height_scale = 1.0f;
    terrain_desc.uv_scale = Vec2(10.0f);
    terrain_desc.height_function = [](float x, float z) {
        return IslandHeight(x, z);
    };

    Terrain terrain;
    if (!terrain.Initialize(renderer, terrain_desc)) {
        LOG_ERROR("Failed to initialize procedural island terrain");
        return -1;
    }

    Material terrain_material = MakeTerrainMaterial();
    terrain_material.SetShader(pipeline);
    const MaterialHandle terrain_material_handle =
        assets->CreateMaterialHandle(terrain_material);
    auto terrain_node =
        terrain.CreateNode(scene, terrain_material_handle);
    if (!terrain_node) return -1;

    AddNode(scene, assets, pipeline, meshes.cone, "floating_island_core",
            {0.0f, -4.8f, 0.0f}, {31.0f, 8.0f, 27.0f},
            {0.15f, 0.13f, 0.12f, 1.0f}, {Pi<float>(), 0.0f, 0.0f});
    AddNode(scene, assets, pipeline, meshes.icosphere, "moon_anchor",
            {-22.0f, -2.2f, 20.0f}, {3.6f, 2.4f, 3.6f},
            {0.18f, 0.17f, 0.16f, 1.0f});
    AddNode(scene, assets, pipeline, meshes.icosphere, "moon_anchor_b",
            {24.0f, -1.6f, -18.0f}, {2.8f, 1.7f, 2.8f},
            {0.20f, 0.18f, 0.16f, 1.0f});

    std::vector<Cell> cells(kMapSize * kMapSize);
    auto generate_cells = [&]() {
        for (int z = 0; z < kMapSize; ++z) {
            for (int x = 0; x < kMapSize; ++x) {
                const Vec2 world = CellToWorld(x, z);
                Cell cell;
                cell.height = IslandHeight(world.x, world.y);
                const float radial = IslandRadial(world.x, world.y);
                cell.island = radial < 0.98f && cell.height > -0.55f;
                const float local_noise =
                    SmoothNoise(world.x * 0.18f + 5.0f, world.y * 0.18f - 8.0f);
                cell.fertility = Clamp(
                    1.15f - radial * 0.95f - std::abs(cell.height - 1.45f) * 0.12f +
                        local_noise * 0.32f,
                    0.0f, 1.0f);
                cell.ore = Clamp(
                    (cell.height - 1.4f) * 0.18f +
                        SmoothNoise(world.x * 0.15f - 11.0f, world.y * 0.15f + 7.0f),
                    0.0f, 1.0f);
                cell.ruins = Clamp(
                    SmoothNoise(world.x * 0.24f + 20.0f, world.y * 0.24f + 3.0f) -
                        radial * 0.18f,
                    0.0f, 1.0f);
                cells[CellIndex(x, z)] = std::move(cell);
            }
        }
    };
    generate_cells();

    const std::array<BuildOptionSpec, static_cast<size_t>(BuildOption::Count)>
        build_options = {{
            {.name = "Road",
             .is_road = true,
             .building = BuildingType::Command,
             .cost = Bundle(0.0f, 0.0f, 1.0f, 0.5f, 0.0f, 0.0f),
             .color = Vec4(0.36f, 0.33f, 0.29f, 1.0f)},
            {.name = "Mist Condenser",
             .building = BuildingType::WaterHarvester,
             .cost = Bundle(0.0f, 0.0f, 4.0f, 8.0f, 0.0f, 0.0f),
             .color = Vec4(0.18f, 0.66f, 0.92f, 1.0f)},
            {.name = "Greenhouse",
             .building = BuildingType::Greenhouse,
             .cost = Bundle(0.0f, 0.0f, 5.0f, 7.0f, 0.0f, 0.0f),
             .color = Vec4(0.30f, 0.74f, 0.38f, 1.0f)},
            {.name = "Quarry",
             .building = BuildingType::Quarry,
             .cost = Bundle(0.0f, 0.0f, 4.0f, 8.0f, 0.0f, 0.0f),
             .color = Vec4(0.56f, 0.50f, 0.44f, 1.0f)},
            {.name = "Scrap Yard",
             .building = BuildingType::Scrapper,
             .cost = Bundle(0.0f, 0.0f, 6.0f, 3.0f, 0.0f, 0.0f),
             .color = Vec4(0.86f, 0.52f, 0.26f, 1.0f)},
            {.name = "Solar Array",
             .building = BuildingType::SolarArray,
             .cost = Bundle(0.0f, 0.0f, 3.0f, 7.0f, 0.0f, 0.0f),
             .color = Vec4(0.28f, 0.48f, 0.90f, 1.0f)},
            {.name = "Workshop",
             .building = BuildingType::Workshop,
             .cost = Bundle(0.0f, 0.0f, 10.0f, 14.0f, 3.0f, 0.0f),
             .color = Vec4(0.74f, 0.68f, 0.48f, 1.0f)},
            {.name = "Habitat",
             .building = BuildingType::Habitat,
             .cost = Bundle(0.0f, 0.0f, 7.0f, 9.0f, 0.0f, 1.0f),
             .color = Vec4(0.70f, 0.42f, 0.78f, 1.0f)},
            {.name = "Beacon",
             .building = BuildingType::Beacon,
             .cost = Bundle(12.0f, 0.0f, 24.0f, 26.0f, 18.0f, 8.0f),
             .color = Vec4(0.96f, 0.88f, 0.34f, 1.0f)},
        }};

    std::array<std::string_view, static_cast<size_t>(BuildOption::Count)>
        build_names = {};
    for (size_t i = 0; i < build_names.size(); ++i) {
        build_names[i] = build_options[i].name;
    }

    std::vector<Building> buildings;
    ResourceBundle stock = Bundle(48.0f, 42.0f, 62.0f, 64.0f, 34.0f, 0.0f);
    int selected_build = 0;
    int hover_x = -1;
    int hover_z = -1;
    bool paused = false;
    bool victory = false;
    bool defeat = false;
    float time_scale = 1.0f;
    float sim_minutes = 0.0f;
    float resource_accumulator = 0.0f;
    float beacon_progress = 0.0f;
    std::string status = "Outpost online";

    auto has_resources = [&](const ResourceBundle& cost) {
        for (size_t i = 0; i < kResourceCount; ++i) {
            if (stock[i] + 0.0001f < cost[i]) return false;
        }
        return true;
    };

    auto consume = [&](const ResourceBundle& cost) {
        if (!has_resources(cost)) return false;
        for (size_t i = 0; i < kResourceCount; ++i) stock[i] -= cost[i];
        return true;
    };

    auto add_resources = [&](const ResourceBundle& bundle) {
        for (size_t i = 0; i < kResourceCount; ++i) {
            stock[i] = Clamp(stock[i] + bundle[i], 0.0f, 999.0f);
        }
    };

    auto cell_at = [&](int x, int z) -> Cell& {
        return cells[CellIndex(x, z)];
    };

    auto edge_score = [&](int x, int z) {
        int void_neighbors = 0;
        constexpr std::array<int, 4> dx = {1, -1, 0, 0};
        constexpr std::array<int, 4> dz = {0, 0, 1, -1};
        for (size_t i = 0; i < dx.size(); ++i) {
            const int nx = x + dx[i];
            const int nz = z + dz[i];
            if (!InBounds(nx, nz) || !cell_at(nx, nz).island) ++void_neighbors;
        }
        return static_cast<float>(void_neighbors) / 4.0f;
    };

    auto efficiency_for = [&](BuildingType type, int x, int z) {
        const Cell& cell = cell_at(x, z);
        switch (type) {
            case BuildingType::WaterHarvester:
                return Clamp(0.55f + edge_score(x, z) * 0.85f +
                                      cell.height * 0.035f,
                                  0.35f, 1.65f);
            case BuildingType::Greenhouse:
                return Clamp(0.55f + cell.fertility * 0.95f, 0.30f, 1.55f);
            case BuildingType::Quarry:
                return Clamp(0.55f + cell.ore * 1.05f, 0.30f, 1.70f);
            case BuildingType::Scrapper:
                return Clamp(0.55f + cell.ruins * 0.95f, 0.30f, 1.55f);
            case BuildingType::SolarArray:
                return Clamp(0.75f + std::max(cell.height, 0.0f) * 0.10f,
                                  0.50f, 1.45f);
            case BuildingType::Workshop:
            case BuildingType::Habitat:
            case BuildingType::Beacon:
            case BuildingType::Command:
                return 1.0f;
        }
        return 1.0f;
    };

    auto update_connectivity = [&]() {
        for (auto& cell : cells) cell.road_connected = false;
        if (buildings.empty()) return;
        const int start_x = buildings[0].x;
        const int start_z = buildings[0].z;

        std::queue<IVec2> queue;
        queue.push({start_x, start_z});
        constexpr std::array<int, 4> dx = {1, -1, 0, 0};
        constexpr std::array<int, 4> dz = {0, 0, 1, -1};
        while (!queue.empty()) {
            const IVec2 current = queue.front();
            queue.pop();
            for (size_t i = 0; i < dx.size(); ++i) {
                const int nx = current.x + dx[i];
                const int nz = current.y + dz[i];
                if (!InBounds(nx, nz)) continue;
                Cell& neighbor = cell_at(nx, nz);
                if (!neighbor.road || neighbor.road_connected) continue;
                neighbor.road_connected = true;
                queue.push({nx, nz});
            }
        }

        for (auto& building : buildings) {
            building.connected = building.type == BuildingType::Command;
            if (!building.connected) {
                for (size_t i = 0; i < dx.size(); ++i) {
                    const int nx = building.x + dx[i];
                    const int nz = building.z + dz[i];
                    if (InBounds(nx, nz) && cell_at(nx, nz).road_connected) {
                        building.connected = true;
                        break;
                    }
                }
            }
            building.efficiency =
                building.connected ? efficiency_for(building.type, building.x, building.z) : 0.0f;
        }
    };

    auto touches_network = [&](int x, int z) {
        if (buildings.empty()) return true;
        constexpr std::array<int, 4> dx = {1, -1, 0, 0};
        constexpr std::array<int, 4> dz = {0, 0, 1, -1};
        for (size_t i = 0; i < dx.size(); ++i) {
            const int nx = x + dx[i];
            const int nz = z + dz[i];
            if (!InBounds(nx, nz)) continue;
            if (cell_at(nx, nz).road_connected) return true;
            if (cell_at(nx, nz).building == 0) return true;
        }
        return false;
    };

    auto touches_connected_road = [&](int x, int z) {
        constexpr std::array<int, 4> dx = {1, -1, 0, 0};
        constexpr std::array<int, 4> dz = {0, 0, 1, -1};
        for (size_t i = 0; i < dx.size(); ++i) {
            const int nx = x + dx[i];
            const int nz = z + dz[i];
            if (InBounds(nx, nz) && cell_at(nx, nz).road_connected) {
                return true;
            }
        }
        return false;
    };

    auto create_building_nodes = [&](Building& building) {
        const Vec2 world = CellToWorld(building.x, building.z);
        const float y = cell_at(building.x, building.z).height;
        Vec4 color = Vec4(0.92f);
        MeshHandle top_mesh = meshes.cube;
        Vec3 base_scale(0.88f, 0.42f, 0.88f);
        Vec3 top_scale(0.72f, 0.58f, 0.72f);
        Vec3 top_offset(0.0f, 0.52f, 0.0f);
        Vec3 top_rotation(0.0f);

        switch (building.type) {
            case BuildingType::Command:
                color = {0.36f, 0.78f, 0.76f, 1.0f};
                top_mesh = meshes.icosphere;
                base_scale = {1.35f, 0.55f, 1.35f};
                top_scale = {0.90f, 0.90f, 0.90f};
                top_offset.y = 0.78f;
                break;
            case BuildingType::WaterHarvester:
                color = {0.18f, 0.66f, 0.92f, 1.0f};
                top_mesh = meshes.cylinder;
                top_scale = {0.58f, 0.86f, 0.58f};
                break;
            case BuildingType::Greenhouse:
                color = {0.30f, 0.74f, 0.38f, 1.0f};
                top_mesh = meshes.sphere;
                base_scale = {1.05f, 0.30f, 1.05f};
                top_scale = {1.05f, 0.55f, 1.05f};
                break;
            case BuildingType::Quarry:
                color = {0.56f, 0.50f, 0.44f, 1.0f};
                top_mesh = meshes.cone;
                top_scale = {0.88f, 0.92f, 0.88f};
                break;
            case BuildingType::Scrapper:
                color = {0.86f, 0.52f, 0.26f, 1.0f};
                top_mesh = meshes.icosphere;
                top_scale = {0.70f, 0.52f, 0.70f};
                break;
            case BuildingType::SolarArray:
                color = {0.28f, 0.48f, 0.90f, 1.0f};
                top_mesh = meshes.cube;
                base_scale = {0.72f, 0.26f, 0.72f};
                top_scale = {1.35f, 0.10f, 0.85f};
                top_offset.y = 0.40f;
                top_rotation = {0.0f, Radians(28.0f), 0.0f};
                break;
            case BuildingType::Workshop:
                color = {0.74f, 0.68f, 0.48f, 1.0f};
                top_mesh = meshes.cylinder;
                top_scale = {0.35f, 0.95f, 0.35f};
                top_offset = {0.28f, 0.68f, 0.18f};
                break;
            case BuildingType::Habitat:
                color = {0.70f, 0.42f, 0.78f, 1.0f};
                top_mesh = meshes.capsule;
                top_scale = {0.52f, 0.38f, 0.52f};
                top_offset.y = 0.58f;
                top_rotation = {0.0f, 0.0f, HalfPi<float>()};
                break;
            case BuildingType::Beacon:
                color = {0.96f, 0.88f, 0.34f, 1.0f};
                top_mesh = meshes.cone;
                base_scale = {1.05f, 0.50f, 1.05f};
                top_scale = {0.70f, 1.55f, 0.70f};
                top_offset.y = 0.98f;
                break;
        }

        building.base = AddNodeHandle(
            scene, assets, pipeline, meshes.cube,
            "island_building_base_" + std::to_string(buildings.size()),
            {world.x, y + base_scale.y * 0.5f + 0.05f, world.y},
            base_scale, Mix(color, Vec4(0.18f, 0.18f, 0.16f, 1.0f), 0.38f));
        building.top = AddNodeHandle(
            scene, assets, pipeline, top_mesh,
            "island_building_top_" + std::to_string(buildings.size()),
            {world.x + top_offset.x, y + top_offset.y + 0.35f, world.y + top_offset.z},
            top_scale, color, top_rotation);
    };

    auto refresh_building_materials = [&]() {
        for (auto& building : buildings) {
            Vec4 color = Vec4(0.72f);
            for (const auto& option : build_options) {
                if (!option.is_road && option.building == building.type) {
                    color = option.color;
                    break;
                }
            }
            if (building.type == BuildingType::Command) {
                color = {0.36f, 0.78f, 0.76f, 1.0f};
            }
            const float pulse =
                building.type == BuildingType::Beacon ?
                    0.5f + 0.5f * std::sin(beacon_progress * 0.20f) : 0.0f;
            const Vec4 active_color =
                Mix(color, Vec4(1.0f, 0.96f, 0.62f, 1.0f), pulse * 0.22f);
            const Vec4 dim_color =
                Mix(active_color, Vec4(0.12f, 0.12f, 0.12f, 1.0f), 0.62f);
            if (SceneNode* top = scene->GetNode(building.top)) {
                if (MaterialParameters* overrides =
                        top->GetMaterialOverrides()) {
                    overrides->SetVector4(
                        "baseColorFactor",
                        building.connected ? active_color : dim_color);
                }
            }
            if (SceneNode* base = scene->GetNode(building.base)) {
                if (MaterialParameters* overrides =
                        base->GetMaterialOverrides()) {
                    overrides->SetVector4(
                        "baseColorFactor", building.connected ?
                            Mix(active_color,
                                Vec4(0.20f, 0.20f, 0.18f, 1.0f), 0.42f) :
                            dim_color);
                }
            }
        }
    };

    auto add_road = [&](int x, int z, bool free, bool allow_unconnected) -> bool {
        if (!InBounds(x, z)) return false;
        Cell& cell = cell_at(x, z);
        if (!cell.island || cell.road || cell.building >= 0) return false;
        const ResourceBundle& cost =
            build_options[static_cast<size_t>(BuildOption::Road)].cost;
        if (!allow_unconnected && !touches_network(x, z)) {
            status = "Road must touch the network";
            return false;
        }
        if (!free && !consume(cost)) {
            status = "Not enough resources";
            return false;
        }
        const Vec2 world = CellToWorld(x, z);
        cell.road = true;
        cell.road_node = AddNodeHandle(
            scene, assets, pipeline, meshes.cube,
            "road_" + std::to_string(x) + "_" + std::to_string(z),
            {world.x, cell.height + 0.08f, world.y},
            {0.92f, 0.07f, 0.92f}, {0.36f, 0.33f, 0.29f, 1.0f});
        update_connectivity();
        return true;
    };

    auto add_building = [&](BuildingType type, int x, int z, bool free) -> bool {
        if (!InBounds(x, z)) return false;
        Cell& cell = cell_at(x, z);
        if (!cell.island || cell.road || cell.building >= 0) {
            status = "Cell blocked";
            return false;
        }
        if (static_cast<int>(buildings.size()) >= kMaxBuildings) {
            status = "Building cap reached";
            return false;
        }
        if (type != BuildingType::Command && !touches_connected_road(x, z)) {
            status = "Building needs a connected road";
            return false;
        }

        ResourceBundle cost = EmptyBundle();
        for (const auto& option : build_options) {
            if (!option.is_road && option.building == type) {
                cost = option.cost;
                break;
            }
        }
        if (!free && !consume(cost)) {
            status = "Not enough resources";
            return false;
        }

        Building building;
        building.type = type;
        building.x = x;
        building.z = z;
        building.connected = type == BuildingType::Command;
        building.efficiency = efficiency_for(type, x, z);
        cell.building = static_cast<int>(buildings.size());
        create_building_nodes(building);
        buildings.push_back(std::move(building));
        update_connectivity();
        refresh_building_materials();
        status = "Built " +
            std::string(type == BuildingType::Command ? "Command" : "structure");
        return true;
    };

    auto count_buildings = [&](BuildingType type) {
        return static_cast<int>(std::count_if(
            buildings.begin(), buildings.end(),
            [type](const Building& building) { return building.type == type; }));
    };

    auto reset_colony = [&]() {
        for (auto& cell : cells) {
            if (SceneNode* road_node = scene->GetNode(cell.road_node)) {
                road_node->SetVisible(false);
            }
        }
        for (auto& building : buildings) {
            if (SceneNode* base = scene->GetNode(building.base)) {
                base->SetVisible(false);
            }
            if (SceneNode* top = scene->GetNode(building.top)) {
                top->SetVisible(false);
            }
        }
        generate_cells();
        buildings.clear();
        stock = Bundle(48.0f, 42.0f, 62.0f, 64.0f, 34.0f, 0.0f);
        selected_build = 0;
        hover_x = -1;
        hover_z = -1;
        paused = false;
        victory = false;
        defeat = false;
        time_scale = 1.0f;
        sim_minutes = 0.0f;
        resource_accumulator = 0.0f;
        beacon_progress = 0.0f;
        status = "Outpost online";

        const int cx = kMapSize / 2;
        const int cz = kMapSize / 2;
        add_building(BuildingType::Command, cx, cz, true);
        for (int x = cx - 3; x <= cx + 3; ++x) {
            add_road(x, cz + 1, true, true);
        }
        for (int z = cz - 2; z <= cz + 4; ++z) {
            add_road(cx - 1, z, true, true);
        }
        update_connectivity();
        refresh_building_materials();
    };
    reset_colony();

    SceneNode* cursor = AddNode(
        scene, assets, pipeline, meshes.cube, "cell_cursor",
        {0.0f, 2.0f, 0.0f}, {1.0f, 0.06f, 1.0f},
        {0.95f, 0.90f, 0.25f, 1.0f});
    cursor->SetVisible(false);

    engine.SetToolUICallback([&](ToolUI& ui) {
        ui.SetNextWindowPosition(18.0f, 18.0f);
        ui.SetNextWindowSize(380.0f, 0.0f);
        if (ui.BeginWindow("Island Outpost")) {
            ui.TextFormat("Buildings %d / %d   Beacon %.0f%%",
                          static_cast<int>(buildings.size()), kMaxBuildings,
                          beacon_progress);
            ui.TextFormat("Storm %.1f / %.0f min",
                          sim_minutes, kScenarioMinutes);
            ui.Separator();
            ui.TextFormat("Water %.0f   Food %.0f   Power %.0f",
                          stock[ResourceIndex(ResourceKind::Water)],
                          stock[ResourceIndex(ResourceKind::Food)],
                          stock[ResourceIndex(ResourceKind::Power)]);
            ui.TextFormat("Stone %.0f   Scrap %.0f   Parts %.0f",
                          stock[ResourceIndex(ResourceKind::Stone)],
                          stock[ResourceIndex(ResourceKind::Scrap)],
                          stock[ResourceIndex(ResourceKind::Parts)]);
            ui.Separator();
            ui.Combo("Build", &selected_build, build_names);
            const BuildOptionSpec& option =
                build_options[static_cast<size_t>(selected_build)];
            ui.TextFormat("Cost W %.0f F %.0f S %.0f Sc %.0f P %.0f Pa %.0f",
                          option.cost[0], option.cost[1], option.cost[2],
                          option.cost[3], option.cost[4], option.cost[5]);
            if (hover_x >= 0 && hover_z >= 0) {
                const Cell& cell = cell_at(hover_x, hover_z);
                ui.TextFormat("Cell %d,%d  h %.1f  fert %.0f%%  ore %.0f%%",
                              hover_x, hover_z, cell.height,
                              cell.fertility * 100.0f, cell.ore * 100.0f);
            }
            if (ui.Button(paused ? "Resume" : "Pause")) paused = !paused;
            if (ui.Button("Reset")) reset_colony();
            ui.SliderFloat("Time scale", &time_scale, 0.25f, 8.0f, "%.2f");
            ui.Separator();
            ui.Text(status);
            if (victory) ui.Text("Beacon launched");
            if (defeat) ui.Text("Storm arrived");
        }
        ui.EndWindow();
    });

    OrbitCameraState camera;
    bool previous_left_down = false;
    bool rotating_camera = false;
    Vec2 last_mouse_position(0.0f);
    const SceneNodeHandle sun_light_handle =
        scene->CreateLight("sun_light", LightComponentType::Directional);
    if (LightComponent* sun_light = scene->GetLight(sun_light_handle)) {
        sun_light->SetColor(Vec3(1.0f, 0.94f, 0.78f));
        sun_light->SetIntensity(4.4f);
    } else {
        return -1;
    }

    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        const IKeyboardDevice* keyboard = input->GetKeyboard();
        const IMouseDevice* mouse = input->GetMouse();
        if (keyboard->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
        }

        constexpr std::array<KeyCode, static_cast<size_t>(BuildOption::Count)>
            kBuildKeys = {
                KeyCode::Number1, KeyCode::Number2, KeyCode::Number3,
                KeyCode::Number4, KeyCode::Number5, KeyCode::Number6,
                KeyCode::Number7, KeyCode::Number8, KeyCode::Number9};
        for (int i = 0; i < static_cast<int>(BuildOption::Count); ++i) {
            if (keyboard->IsKeyDown(kBuildKeys[static_cast<size_t>(i)])) {
                selected_build = i;
            }
        }

        const Vec2 mouse_position = mouse->GetPosition();
        const bool right_down = mouse->IsButtonDown(MouseButton::Right);
        if (right_down) {
            if (!rotating_camera) {
                rotating_camera = true;
                last_mouse_position = mouse_position;
            } else {
                const float sensitivity = 0.0032f;
                const Vec2 delta = mouse_position - last_mouse_position;
                camera.yaw -= delta.x * sensitivity;
                camera.pitch -= delta.y * sensitivity;
                camera.pitch = Clamp(
                    camera.pitch, Radians(32.0f), Radians(72.0f));
                last_mouse_position = mouse_position;
            }
        } else {
            rotating_camera = false;
        }

        const float scroll = mouse->GetScrollDelta().y;
        if (std::abs(scroll) > 0.001f) {
            camera.distance =
                Clamp(camera.distance - scroll * 2.0f, 25.0f, 65.0f);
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
            camera.target += Normalize(pan) * delta_time * 14.0f;
            camera.target.x = Clamp(camera.target.x, -19.0f, 19.0f);
            camera.target.z = Clamp(camera.target.z, -16.0f, 16.0f);
        }

        const CameraView camera_view =
            MakeCameraView(camera, renderer, sim_minutes);
        hover_x = -1;
        hover_z = -1;
        Vec3 hit;
        if (ScreenToPlane(
                window, mouse, camera_view.view_projection, 0.0f, &hit) &&
            WorldToCell(hit, &hover_x, &hover_z)) {
            const Cell& cell = cell_at(hover_x, hover_z);
            if (cell.island) {
                const Vec2 world = CellToWorld(hover_x, hover_z);
                cursor->SetVisible(true);
                cursor->GetTransform().SetPosition(
                    {world.x, cell.height + 0.12f, world.y});
                if (MaterialParameters* overrides =
                        cursor->GetMaterialOverrides()) {
                    overrides->SetVector4("baseColorFactor",
                    cell.building < 0 && !cell.road ?
                        Vec4(0.95f, 0.90f, 0.25f, 1.0f) :
                        Vec4(0.95f, 0.25f, 0.18f, 1.0f));
                }
            } else {
                cursor->SetVisible(false);
            }
        } else {
            cursor->SetVisible(false);
        }

        const bool left_down = mouse->IsButtonDown(MouseButton::Left);
        if (left_down && !previous_left_down && !victory && !defeat &&
            hover_x >= 0 && hover_z >= 0) {
            const BuildOptionSpec& option =
                build_options[static_cast<size_t>(selected_build)];
            if (option.is_road) {
                if (add_road(hover_x, hover_z, false, false)) {
                    status = "Road extended";
                }
            } else {
                if (add_building(option.building, hover_x, hover_z, false)) {
                    status = "Built " + std::string(option.name);
                }
            }
            update_connectivity();
            refresh_building_materials();
        }
        previous_left_down = left_down;

        const float step =
            (paused || victory || defeat) ? 0.0f :
            std::min(delta_time * time_scale, 0.12f);
        sim_minutes += step * 0.35f;
        resource_accumulator += step;

        while (resource_accumulator >= 1.0f) {
            resource_accumulator -= 1.0f;
            update_connectivity();
            int active_habitats = 0;
            for (const auto& building : buildings) {
                if (building.type == BuildingType::Habitat && building.connected &&
                    has_resources(Bundle(0.35f, 0.45f, 0.0f, 0.0f, 0.0f, 0.0f))) {
                    ++active_habitats;
                }
            }
            const float worker_bonus = 1.0f + active_habitats * 0.07f;

            for (auto& building : buildings) {
                if (!building.connected) continue;
                const float e = building.efficiency * worker_bonus;
                switch (building.type) {
                    case BuildingType::Command:
                        add_resources(Bundle(0.0f, 0.0f, 0.15f, 0.15f, 0.2f, 0.0f));
                        break;
                    case BuildingType::WaterHarvester:
                        add_resources(Bundle(2.3f * e, 0.0f, 0.0f, 0.0f, -0.15f, 0.0f));
                        break;
                    case BuildingType::Greenhouse:
                        if (consume(Bundle(1.0f, 0.0f, 0.0f, 0.0f, 0.45f, 0.0f))) {
                            add_resources(Bundle(0.0f, 1.9f * e, 0.0f, 0.0f, 0.0f, 0.0f));
                        }
                        break;
                    case BuildingType::Quarry:
                        if (consume(Bundle(0.0f, 0.0f, 0.0f, 0.0f, 0.65f, 0.0f))) {
                            add_resources(Bundle(0.0f, 0.0f, 1.9f * e, 0.0f, 0.0f, 0.0f));
                        }
                        break;
                    case BuildingType::Scrapper:
                        if (consume(Bundle(0.0f, 0.0f, 0.0f, 0.0f, 0.55f, 0.0f))) {
                            add_resources(Bundle(0.0f, 0.0f, 0.0f, 1.7f * e, 0.0f, 0.0f));
                        }
                        break;
                    case BuildingType::SolarArray:
                        add_resources(Bundle(0.0f, 0.0f, 0.0f, 0.0f, 2.4f * e, 0.0f));
                        break;
                    case BuildingType::Workshop:
                        if (consume(Bundle(0.0f, 0.0f, 1.0f, 2.0f, 1.2f, 0.0f))) {
                            add_resources(Bundle(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.75f * e));
                        }
                        break;
                    case BuildingType::Habitat:
                        consume(Bundle(0.35f, 0.45f, 0.0f, 0.0f, 0.0f, 0.0f));
                        break;
                    case BuildingType::Beacon:
                        if (consume(Bundle(0.45f, 0.0f, 0.0f, 0.0f, 2.1f, 0.34f))) {
                            beacon_progress = Clamp(
                                beacon_progress + 1.15f * e, 0.0f, 100.0f);
                        }
                        break;
                }
            }
            if (count_buildings(BuildingType::Beacon) == 0) {
                status = "Launch beacon required";
            } else if (beacon_progress < 100.0f) {
                status = "Beacon charging";
            }
            refresh_building_materials();
        }

        if (beacon_progress >= 100.0f) {
            victory = true;
            status = "Beacon launched";
        }
        if (sim_minutes >= kScenarioMinutes && !victory) {
            defeat = true;
            status = "Storm arrived";
        }

        scene->SetRenderView(
            camera_view.view_projection, camera_view.position, sim_minutes);
        if (LightComponent* sun_light = scene->GetLight(sun_light_handle)) {
            sun_light->SetDirection(Vec3(0.52f, 0.88f, 0.36f));
        }
    });

    engine.Run();
    terrain.Cleanup();
    return 0;
}
