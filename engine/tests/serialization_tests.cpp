#include <leisure/serialization/save_system.h>
#include <leisure/serialization/serialization_value.h>

#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace leisure {
namespace {

std::filesystem::path MakeUniqueTempDir() {
    const std::filesystem::path base =
        std::filesystem::temp_directory_path() /
        std::filesystem::path("leisure_serialization_tests");
    std::filesystem::create_directories(base);
    for (int index = 0; index < 10000; ++index) {
        std::filesystem::path candidate =
            base / ("case_" + std::to_string(index));
        std::error_code error;
        if (std::filesystem::create_directory(candidate, error)) {
            return candidate;
        }
    }
    return base / "case_fallback";
}

std::string ReadText(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    std::string contents(
        (std::istreambuf_iterator<char>(stream)),
        std::istreambuf_iterator<char>());
    return contents;
}

void WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << text;
}

std::filesystem::path AppendSuffix(std::filesystem::path path, const char* suffix) {
    path += suffix;
    return path;
}

class SerializationTests : public ::testing::Test {
protected:
    void SetUp() override {
        temp_dir_ = MakeUniqueTempDir();
    }

    void TearDown() override {
        std::error_code error;
        std::filesystem::remove_all(temp_dir_, error);
    }

    std::filesystem::path SavePath(std::string name = "save.lesave") const {
        return temp_dir_ / std::move(name);
    }

    std::filesystem::path temp_dir_;
};

TEST_F(SerializationTests, SaveRoundTripsPayloadMetadataAndCustomVersions) {
    SaveSystemConfig config;
    config.current_schema_version = 3;
    config.engine_version = "test-engine";
    SaveSystem saves(config);

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("name", "Player");
    payload.Set("level", 7);
    payload.Set("health", 42.5);
    payload.Set("alive", true);

    const SaveOperationResult save_result =
        saves.Save(SavePath(), payload, {{"inventory", 2}});
    ASSERT_TRUE(save_result.success) << save_result.error;

    const SaveLoadResult load_result = saves.Load(SavePath());
    ASSERT_TRUE(load_result.success) << load_result.error;
    EXPECT_FALSE(load_result.used_backup);
    EXPECT_EQ(load_result.metadata.schema_version, 3u);
    EXPECT_EQ(load_result.metadata.engine_version, "test-engine");
    EXPECT_EQ(load_result.metadata.custom_versions.at("inventory"), 2u);
    EXPECT_EQ(load_result.payload.GetString(std::string_view("name")),
              "Player");
    EXPECT_EQ(load_result.payload.GetInteger("level"), 7);
    EXPECT_DOUBLE_EQ(load_result.payload.GetNumber("health"), 42.5);
    EXPECT_TRUE(load_result.payload.GetBoolean("alive"));
}

TEST_F(SerializationTests, SaveAsyncRoundTripsPayloadAndCustomVersions) {
    SaveSystemConfig config;
    config.current_schema_version = 2;
    config.engine_version = "async-engine";
    SaveSystem saves(config);

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("name", "AsyncPlayer");
    payload.Set("level", 11);

    SaveOperationResult save_result =
        saves.SaveAsync(SavePath(), payload, {{"async", 4}}).get();
    ASSERT_TRUE(save_result.success) << save_result.error;

    const SaveLoadResult load_result = saves.Load(SavePath());
    ASSERT_TRUE(load_result.success) << load_result.error;
    EXPECT_EQ(load_result.metadata.schema_version, 2u);
    EXPECT_EQ(load_result.metadata.engine_version, "async-engine");
    EXPECT_EQ(load_result.metadata.custom_versions.at("async"), 4u);
    EXPECT_EQ(load_result.payload.GetString(std::string_view("name")),
              "AsyncPlayer");
    EXPECT_EQ(load_result.payload.GetInteger("level"), 11);
}

TEST_F(SerializationTests, SaveAsyncReportsEmptyPathFailure) {
    SaveSystem saves;

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("name", "NoPath");

    const SaveOperationResult save_result =
        saves.SaveAsync({}, payload).get();
    EXPECT_FALSE(save_result.success);
    EXPECT_EQ(save_result.error, "Save path is empty");
}

TEST_F(SerializationTests, SaveReportsEmptyPathFailure) {
    SaveSystem saves;

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("name", "NoPath");

    const SaveOperationResult save_result = saves.Save({}, payload);
    EXPECT_FALSE(save_result.success);
    EXPECT_EQ(save_result.error, "Save path is empty");
}

TEST_F(SerializationTests, SaveReportsDirectoryCreationFailure) {
    SaveSystem saves;

    const std::filesystem::path blocker = temp_dir_ / "blocked";
    WriteText(blocker, "not a directory");

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("name", "BlockedPath");

    const SaveOperationResult save_result =
        saves.Save(blocker / "save.lesave", payload);

    EXPECT_FALSE(save_result.success);
    EXPECT_NE(save_result.error.find("Failed to create save directory:"),
              std::string::npos);
    EXPECT_FALSE(std::filesystem::exists(blocker / "save.lesave"));
}

TEST_F(SerializationTests, SaveReportsDirectoryTargetFailure) {
    SaveSystem saves;
    const std::filesystem::path directory_target =
        temp_dir_ / "directory_target.lesave";
    std::filesystem::create_directories(directory_target);

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("name", "DirectoryTarget");

    const SaveOperationResult save_result =
        saves.Save(directory_target, payload);

    EXPECT_FALSE(save_result.success);
    EXPECT_EQ(save_result.error, "Save path points to a directory");
    EXPECT_TRUE(std::filesystem::is_directory(directory_target));
    EXPECT_FALSE(std::filesystem::exists(
        AppendSuffix(directory_target, ".bak")));
    EXPECT_FALSE(std::filesystem::exists(
        AppendSuffix(directory_target, ".tmp")));
}

TEST_F(SerializationTests, ConcurrentSaveAsyncToSamePathCommitsValidSave) {
    SaveSystem saves;
    const std::filesystem::path path = SavePath();
    constexpr int kSaveCount = 16;

    std::vector<std::future<SaveOperationResult>> futures;
    futures.reserve(kSaveCount);
    for (int index = 0; index < kSaveCount; ++index) {
        SerializationValue payload = SerializationValue::MakeObject();
        payload.Set("index", index);
        futures.push_back(saves.SaveAsync(path, payload));
    }

    for (auto& future : futures) {
        const SaveOperationResult save_result = future.get();
        EXPECT_TRUE(save_result.success) << save_result.error;
    }

    const SaveLoadResult load_result = saves.Load(path);
    ASSERT_TRUE(load_result.success) << load_result.error;
    const int64_t index = load_result.payload.GetInteger("index");
    EXPECT_GE(index, 0);
    EXPECT_LT(index, kSaveCount);
}

TEST_F(SerializationTests, LoadAppliesSequentialMigrations) {
    SaveSystemConfig old_config;
    old_config.current_schema_version = 1;
    SaveSystem old_saves(old_config);

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("score", 10);
    ASSERT_TRUE(old_saves.Save(SavePath(), payload).success);

    SaveSystemConfig new_config;
    new_config.current_schema_version = 3;
    SaveSystem new_saves(new_config);
    new_saves.RegisterMigration(
        1,
        [](SerializationValue& value, SaveMetadata& metadata,
           std::string*) {
            value.Set("schema_one_seen", true);
            metadata.custom_versions["migration_one"] = 1;
            return true;
        });
    new_saves.RegisterMigration(
        2,
        [](SerializationValue& value, SaveMetadata& metadata,
           std::string*) {
            value.Set("score", value.GetInteger("score") + 5);
            metadata.custom_versions["migration_two"] = 1;
            return true;
        });

    const SaveLoadResult load_result = new_saves.Load(SavePath());
    ASSERT_TRUE(load_result.success) << load_result.error;
    EXPECT_EQ(load_result.metadata.schema_version, 3u);
    EXPECT_TRUE(load_result.payload.GetBoolean("schema_one_seen"));
    EXPECT_EQ(load_result.payload.GetInteger("score"), 15);
    EXPECT_EQ(load_result.metadata.custom_versions.at("migration_one"), 1u);
    EXPECT_EQ(load_result.metadata.custom_versions.at("migration_two"), 1u);
}

TEST_F(SerializationTests, LoadFailsWhenRequiredMigrationIsMissing) {
    SaveSystemConfig old_config;
    old_config.current_schema_version = 1;
    SaveSystem old_saves(old_config);

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("score", 10);
    ASSERT_TRUE(old_saves.Save(SavePath(), payload).success);

    SaveSystemConfig new_config;
    new_config.current_schema_version = 2;
    SaveSystem new_saves(new_config);

    const SaveLoadResult load_result = new_saves.Load(SavePath());
    EXPECT_FALSE(load_result.success);
    EXPECT_EQ(load_result.error, "Missing migration from schema version 1");
}

TEST_F(SerializationTests, LoadRejectsNewerSchemaVersion) {
    SaveSystemConfig future_config;
    future_config.current_schema_version = 5;
    SaveSystem future_saves(future_config);

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("score", 10);
    ASSERT_TRUE(future_saves.Save(SavePath(), payload).success);

    SaveSystemConfig current_config;
    current_config.current_schema_version = 3;
    SaveSystem current_saves(current_config);

    const SaveLoadResult load_result = current_saves.Load(SavePath());
    EXPECT_FALSE(load_result.success);
    EXPECT_EQ(load_result.error, "Save was created by a newer schema version");
}

TEST_F(SerializationTests, LoadRejectsChecksumMismatch) {
    SaveSystem saves;

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("name", "Player");
    ASSERT_TRUE(saves.Save(SavePath(), payload).success);

    std::string contents = ReadText(SavePath());
    const std::string old_text = "\"Player\"";
    const std::string new_text = "\"Enemy\"";
    const std::size_t position = contents.find(old_text);
    ASSERT_NE(position, std::string::npos);
    contents.replace(position, old_text.size(), new_text);
    WriteText(SavePath(), contents);

    const SaveLoadResult load_result = saves.Load(SavePath());
    EXPECT_FALSE(load_result.success);
    EXPECT_EQ(load_result.error, "Save checksum mismatch");
}

TEST_F(SerializationTests, LoadUsesBackupWhenPrimaryIsInvalid) {
    SaveSystem saves;

    SerializationValue old_payload = SerializationValue::MakeObject();
    old_payload.Set("slot", "backup");
    ASSERT_TRUE(saves.Save(SavePath(), old_payload).success);

    SerializationValue new_payload = SerializationValue::MakeObject();
    new_payload.Set("slot", "primary");
    ASSERT_TRUE(saves.Save(SavePath(), new_payload).success);
    ASSERT_TRUE(std::filesystem::exists(AppendSuffix(SavePath(), ".bak")));

    WriteText(SavePath(), "{ not valid json");

    const SaveLoadResult load_result = saves.Load(SavePath());
    ASSERT_TRUE(load_result.success) << load_result.error;
    EXPECT_TRUE(load_result.used_backup);
    EXPECT_EQ(load_result.payload.GetString(std::string_view("slot")),
              "backup");
}

TEST_F(SerializationTests, AsyncRepairRetainsBackupAndResumesOrdinaryRotation) {
    SaveSystem saves;
    const auto primary = SavePath();
    const auto backup = AppendSuffix(primary, ".bak");
    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("revision", 1);
    ASSERT_TRUE(saves.Save(primary, payload).success);
    payload.Set("revision", 2);
    ASSERT_TRUE(saves.Save(primary, payload).success);
    const auto good_backup = ReadText(backup);
    ASSERT_FALSE(good_backup.empty());
    WriteText(primary, "damaged primary");
    ASSERT_TRUE(saves.Load(primary).used_backup);

    payload.Set("revision", 3);
    auto repaired = saves.SaveAsync(primary, payload, {}, SaveBackupMode::PreserveExisting).get();
    ASSERT_TRUE(repaired.success) << repaired.error;
    EXPECT_EQ(ReadText(backup), good_backup);
    EXPECT_EQ(saves.Load(primary).payload.GetInteger("revision"), 3);

    const auto repaired_bytes = ReadText(primary);
    payload.Set("revision", 4);
    ASSERT_TRUE(saves.Save(primary, payload).success);
    EXPECT_EQ(ReadText(backup), repaired_bytes);
}

#if defined(_WIN32)
TEST_F(SerializationTests, LockedPrimaryDoesNotRemoveAnExistingBackup) {
    SaveSystem saves;
    for (const auto mode : {SaveBackupMode::Rotate, SaveBackupMode::PreserveExisting}) {
        const bool repair = mode == SaveBackupMode::PreserveExisting;
        const auto primary = SavePath(repair ? "repair.lesave" : "regular.lesave");
        const auto backup = AppendSuffix(primary, ".bak");
        SerializationValue payload = SerializationValue::MakeObject();
        payload.Set("revision", 1);
        ASSERT_TRUE(saves.Save(primary, payload).success);
        payload.Set("revision", 2);
        ASSERT_TRUE(saves.Save(primary, payload).success);
        const auto good_backup = ReadText(backup);
        ASSERT_FALSE(good_backup.empty());
        if (repair) WriteText(primary, "damaged primary");
        const auto previous_primary = ReadText(primary);

        // Read access is allowed, but neither file replacement nor rename can
        // remove the primary until the foreign reader releases it.
        const HANDLE reader = CreateFileW(primary.c_str(), GENERIC_READ, FILE_SHARE_READ,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        ASSERT_NE(reader, INVALID_HANDLE_VALUE);
        const auto recovered = repair ? saves.Load(primary) : SaveLoadResult{};
        payload.Set("revision", 3);
        const auto failed = saves.Save(primary, payload, {}, mode);
        CloseHandle(reader);

        if (repair) EXPECT_TRUE(recovered.used_backup);
        ASSERT_FALSE(failed.success);
        EXPECT_EQ(ReadText(primary), previous_primary);
        EXPECT_EQ(ReadText(backup), good_backup);
        const auto retried = saves.Save(primary, payload, {}, mode);
        ASSERT_TRUE(retried.success) << retried.error;
        EXPECT_EQ(ReadText(backup), repair ? good_backup : previous_primary);
    }
}
#endif

TEST_F(SerializationTests, UnicodePathsPreserveTempBackupAndAsyncCommits) {
    const auto path = temp_dir_ /
        std::filesystem::path(u8"中文 user data 🌸") /
        std::filesystem::path(u8"天空 save 🌸.lesave");
    auto temporary = path;
    temporary += ".tmp";
    auto backup = path;
    backup += ".bak";
    SaveSystem saves;
    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("revision", 1);
    auto result = saves.Save(path, payload);
    ASSERT_TRUE(result.success) << result.error;
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_FALSE(std::filesystem::exists(temporary));

    payload.Set("revision", 2);
    result = saves.SaveAsync(path, payload).get();
    ASSERT_TRUE(result.success) << result.error;
    ASSERT_TRUE(std::filesystem::exists(backup));
    EXPECT_FALSE(std::filesystem::exists(temporary));
    const auto loaded = saves.Load(path);
    ASSERT_TRUE(loaded.success) << loaded.error;
    EXPECT_FALSE(loaded.used_backup);
    EXPECT_EQ(loaded.payload.GetInteger("revision"), 2);
    EXPECT_EQ(saves.Load(backup).payload.GetInteger("revision"), 1);

    // A failed temporary write must preserve both existing files byte for byte.
    const std::string primary_bytes = ReadText(path);
    const std::string backup_bytes = ReadText(backup);
    ASSERT_TRUE(std::filesystem::create_directory(temporary));
    payload.Set("revision", 3);
    EXPECT_FALSE(saves.Save(path, payload).success);
    EXPECT_EQ(ReadText(path), primary_bytes);
    EXPECT_EQ(ReadText(backup), backup_bytes);
    ASSERT_TRUE(std::filesystem::remove(temporary));

    WriteText(path, "{ interrupted Unicode-path write");
    auto recovered = saves.Load(path);
    ASSERT_TRUE(recovered.success) << recovered.error;
    EXPECT_TRUE(recovered.used_backup);
    EXPECT_EQ(recovered.payload.GetInteger("revision"), 1);
    ASSERT_TRUE(std::filesystem::remove(path));
    recovered = saves.Load(path);
    ASSERT_TRUE(recovered.success) << recovered.error;
    EXPECT_TRUE(recovered.used_backup);
    EXPECT_EQ(recovered.payload.GetInteger("revision"), 1);
}

}  // namespace
}  // namespace leisure
