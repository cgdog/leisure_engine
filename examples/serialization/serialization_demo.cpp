
#include <leisure/core/engine.h>
#include <leisure/serialization/save_system.h>
#include <leisure/ui/tool_ui.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>

using namespace leisure;

namespace {

struct PlayerState {
    int health = 100;
    int coins = 25;
    int experience = 10;
    bool hard_mode = false;
};

SerializationValue BuildPayload(const PlayerState& player) {
    SerializationValue payload = SerializationValue::MakeObject();
    SerializationValue player_data = SerializationValue::MakeObject();
    player_data.Set("health", player.health);
    player_data.Set("coins", player.coins);
    player_data.Set("experience", player.experience);
    player_data.Set(
        "difficulty", player.hard_mode ? "hard" : "normal");

    SerializationValue inventory = SerializationValue::MakeArray();
    inventory.AsArray().emplace_back("starter_sword");
    inventory.AsArray().emplace_back("health_potion");
    player_data.Set("inventory", std::move(inventory));
    payload.Set("player", std::move(player_data));
    payload.Set("temporary_frame_counter", 12345);
    return payload;
}

SerializationValue BuildLegacyPayload(const PlayerState& player) {
    SerializationValue payload = SerializationValue::MakeObject();
    SerializationValue player_data = SerializationValue::MakeObject();
    player_data.Set("health", player.health);
    player_data.Set("coins", player.coins);
    player_data.Set("xp", player.experience);
    payload.Set("player", std::move(player_data));
    return payload;
}

void ApplyPayload(
    const SerializationValue& payload, PlayerState* player) {
    const SerializationValue* player_data = payload.Find("player");
    if (!player_data || !player) {
        return;
    }
    player->health = static_cast<int>(
        player_data->GetInteger("health", 100));
    player->coins = static_cast<int>(
        player_data->GetInteger("coins", 0));
    player->experience = static_cast<int>(
        player_data->GetInteger("experience", 0));
    player->hard_mode =
        player_data->GetString("difficulty", "normal") == "hard";
}

}  // namespace

int main(int argc, char* argv[]) {
    EngineConfig engine_config;
    engine_config.window_title = "Leisure Engine - Serialization";
    engine_config.window_width = 900;
    engine_config.window_height = 620;
    engine_config.enable_tool_ui = true;

    Engine engine;
    if (!engine.Initialize(engine_config)) {
        return -1;
    }

    SaveSystem saves({
        .current_schema_version = 2,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    saves.RegisterMigration(
        1,
        [](SerializationValue& payload, SaveMetadata& metadata,
           std::string*) {
            SerializationValue* player = payload.Find("player");
            if (player) {
                if (SerializationValue* xp = player->Find("xp")) {
                    player->Set("experience", xp->GetInteger());
                    player->Erase("xp");
                }
                if (!player->Contains("difficulty")) {
                    player->Set("difficulty", "normal");
                }
            }
            metadata.custom_versions[
                "2af1df8c-player-progression"] = 2;
            return true;
        });

    const std::filesystem::path save_path =
        engine.GetRuntimePaths()->UserDataRoot() /
        "serialization_demo_save.json";
    PlayerState player;
    std::future<SaveOperationResult> pending_save;
    std::string status = "Ready";
    bool loaded_from_backup = false;

    ApplicationCallbacks application;
    application.on_tool_ui = ([&](ToolUI& ui) {
        if (pending_save.valid() &&
            pending_save.wait_for(std::chrono::seconds(0)) ==
                std::future_status::ready) {
            SaveOperationResult result = pending_save.get();
            status = result.success ?
                "Async save completed" : result.error;
        }

        ui.SetNextWindowSize(580.0f, 500.0f);
        if (ui.BeginWindow("Serialization & Save Demo")) {
            ui.Text("Versioned JSON, migrations, async safe writes");
            ui.TextFormat(
                "Path: %s", save_path.string().c_str());
            ui.Separator();
            ui.SliderInt("Health", &player.health, 0, 200);
            ui.SliderInt("Coins", &player.coins, 0, 9999);
            ui.SliderInt(
                "Experience", &player.experience, 0, 5000);
            ui.Checkbox("Hard mode", &player.hard_mode);

            ui.Separator();
            if (ui.Button("Save asynchronously")) {
                pending_save = saves.SaveAsync(
                    save_path, BuildPayload(player),
                    {{"2af1df8c-player-progression", 2}});
                status = "Saving on worker thread...";
            }
            if (ui.Button("Load save")) {
                SaveLoadResult result = saves.Load(save_path);
                if (result.success) {
                    ApplyPayload(result.payload, &player);
                    loaded_from_backup = result.used_backup;
                    status = result.used_backup ?
                        "Loaded .bak after primary failed validation" :
                        "Loaded current save";
                } else {
                    status = result.error;
                }
            }
            if (ui.Button("Write legacy v1 save")) {
                SaveSystem legacy({
                    .current_schema_version = 1,
                    .engine_version = "0.0.1",
                    .keep_backup = true,
                });
                SaveOperationResult result = legacy.Save(
                    save_path, BuildLegacyPayload(player),
                    {{"2af1df8c-player-progression", 1}});
                status = result.success ?
                    "Wrote v1 save; Load will migrate it to v2" :
                    result.error;
            }
            if (ui.Button("Corrupt primary (test .bak fallback)")) {
                std::ofstream corrupt(
                    save_path, std::ios::binary | std::ios::trunc);
                corrupt << "{ intentionally_corrupted";
                status = "Primary corrupted; press Load save";
            }

            ui.Separator();
            ui.TextFormat(
                "Schema target: %u", saves.GetCurrentSchemaVersion());
            ui.TextFormat(
                "Backup fallback used: %s",
                loaded_from_backup ? "yes" : "no");
            ui.Text(status);
            ui.Text(
                "Unknown/deleted fields are ignored; missing fields use defaults.");
        }
        ui.EndWindow();
    });

    engine.Run(application);
    if (pending_save.valid()) {
        pending_save.wait();
    }
    return 0;
}
