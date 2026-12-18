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

/** Per-feature version numbers embedded alongside the schema version. */
using SaveCustomVersions = std::map<std::string, uint32_t>;

/** Save format, versioning, and backup behavior. */
struct SaveSystemConfig {
    /** Schema version written by new saves and targeted by migrations. */
    uint32_t current_schema_version = 1;
    /** Engine/application version string embedded in metadata. */
    std::string engine_version = "0.0.1";
    /** Preserves the previous valid file as a .bak recovery candidate. */
    bool keep_backup = true;
};

/** Controls whether this write replaces the existing recovery copy. */
enum class SaveBackupMode {
    /** When backups are enabled, move the current primary into the backup. */
    Rotate,
    /** Keep the backup intact while repairing a primary after recovery. */
    PreserveExisting,
};

/** Version and timestamp metadata stored in a save envelope. */
struct SaveMetadata {
    /** Payload schema version. */
    uint32_t schema_version = 1;
    /** Engine/application version that wrote the file. */
    std::string engine_version;
    /** UTC save timestamp encoded as text. */
    std::string saved_at_utc;
    /** Feature-specific version map. */
    SaveCustomVersions custom_versions;
};

/** Result of a synchronous or asynchronous write. */
struct SaveOperationResult {
    /** Whether the file was committed successfully. */
    bool success = false;
    /** Human-readable failure detail; empty on success. */
    std::string error;
};

/** Result of loading, validating, recovering, and migrating a save. */
struct SaveLoadResult {
    /** Whether a valid payload was produced. */
    bool success = false;
    /** Whether recovery used the .bak file instead of the primary file. */
    bool used_backup = false;
    /** Human-readable failure detail; empty on success. */
    std::string error;
    /** Validated and migrated save metadata. */
    SaveMetadata metadata;
    /** Validated and migrated application payload. */
    SerializationValue payload;
};

/** Versioned JSON save service with checksums, migrations, and recovery. */
class SaveSystem {
public:
    /** Callback that upgrades one schema version to the next. */
    using Migration = std::function<bool(
        SerializationValue& payload, SaveMetadata& metadata,
        std::string* error)>;

    /** Creates a save service with fixed schema and backup settings. */
    explicit SaveSystem(const SaveSystemConfig& config = {});
    /** Waits for owned asynchronous work and releases implementation state. */
    ~SaveSystem();

    SaveSystem(const SaveSystem&) = delete;
    SaveSystem& operator=(const SaveSystem&) = delete;

    /** Registers the migration for a specific source schema version. */
    void RegisterMigration(
        uint32_t from_schema_version, Migration migration);

    /** Atomically writes metadata and payload to a checksummed envelope. */
    SaveOperationResult Save(
        const std::filesystem::path& path,
        const SerializationValue& payload,
        const SaveCustomVersions& custom_versions = {}) const;
    /** Writes with explicit backup handling when repairing a primary. */
    SaveOperationResult Save(
        const std::filesystem::path& path,
        const SerializationValue& payload,
        const SaveCustomVersions& custom_versions,
        SaveBackupMode backup_mode) const;
    /** Performs Save asynchronously and returns its completion future. */
    std::future<SaveOperationResult> SaveAsync(
        std::filesystem::path path,
        SerializationValue payload,
        SaveCustomVersions custom_versions = {}) const;
    /** Performs a write asynchronously with explicit backup handling. */
    std::future<SaveOperationResult> SaveAsync(
        std::filesystem::path path,
        SerializationValue payload,
        SaveCustomVersions custom_versions,
        SaveBackupMode backup_mode) const;
    /** Loads, validates, recovers, and migrates a save file. */
    SaveLoadResult Load(const std::filesystem::path& path) const;

    /** Returns the schema version written by this SaveSystem. */
    uint32_t GetCurrentSchemaVersion() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
