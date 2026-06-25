#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>

#include "leisure/serialization/serialization_value.h"

namespace leisure {

using SaveCustomVersions = std::map<std::string, uint32_t>;

struct SaveSystemConfig {
    uint32_t current_schema_version = 1;
    std::string engine_version = "0.0.1";
    bool keep_backup = true;
};

struct SaveMetadata {
    uint32_t schema_version = 1;
    std::string engine_version;
    std::string saved_at_utc;
    SaveCustomVersions custom_versions;
};

struct SaveOperationResult {
    bool success = false;
    std::string error;
};

struct SaveLoadResult {
    bool success = false;
    bool used_backup = false;
    std::string error;
    SaveMetadata metadata;
    SerializationValue payload;
};

class SaveSystem {
public:
    using Migration = std::function<bool(
        SerializationValue& payload, SaveMetadata& metadata,
        std::string* error)>;

    explicit SaveSystem(const SaveSystemConfig& config = {});
    ~SaveSystem();

    SaveSystem(const SaveSystem&) = delete;
    SaveSystem& operator=(const SaveSystem&) = delete;

    void RegisterMigration(
        uint32_t from_schema_version, Migration migration);

    SaveOperationResult Save(
        const std::filesystem::path& path,
        const SerializationValue& payload,
        const SaveCustomVersions& custom_versions = {}) const;
    std::future<SaveOperationResult> SaveAsync(
        std::filesystem::path path,
        SerializationValue payload,
        SaveCustomVersions custom_versions = {}) const;
    SaveLoadResult Load(const std::filesystem::path& path) const;

    uint32_t GetCurrentSchemaVersion() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
