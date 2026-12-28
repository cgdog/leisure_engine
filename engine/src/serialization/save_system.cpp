#include "leisure/serialization/save_system.h"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <limits>
#include <mutex>
#include <sstream>
#include <system_error>
#include <utility>

#include <json.hpp>

namespace leisure {
namespace {

using Json = nlohmann::json;

std::filesystem::path WithSuffix(
    std::filesystem::path path, const char* suffix) {
    // Append to the native path. Converting its existing Unicode components to
    // the Windows ANSI code page would make valid save paths unrepresentable.
    path += suffix;
    return path;
}

Json ToJson(const SerializationValue& value) {
    switch (value.GetType()) {
        case SerializationValue::Type::Boolean:
            return value.GetBoolean();
        case SerializationValue::Type::Integer:
            return value.GetInteger();
        case SerializationValue::Type::Number:
            return value.GetNumber();
        case SerializationValue::Type::String:
            return value.GetString();
        case SerializationValue::Type::Object: {
            Json result = Json::object();
            for (const auto& [key, child] : value.AsObject()) {
                result[key] = ToJson(child);
            }
            return result;
        }
        case SerializationValue::Type::Array: {
            Json result = Json::array();
            for (const SerializationValue& child : value.AsArray()) {
                result.push_back(ToJson(child));
            }
            return result;
        }
        case SerializationValue::Type::Null:
        default:
            return nullptr;
    }
}

bool FromJsonArray(const Json& json, SerializationValue* result);
bool FromJsonObject(const Json& json, SerializationValue* result);

bool FromJson(const Json& json, SerializationValue* result) {
    if (!result) {
        return false;
    }
    if (json.is_boolean()) {
        *result = SerializationValue(json.get<bool>());
        return true;
    }
    if (json.is_number_unsigned()) {
        const uint64_t value = json.get<uint64_t>();
        if (value > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
            return false;
        }
        *result = SerializationValue(static_cast<int64_t>(value));
        return true;
    }
    if (json.is_number_integer()) {
        *result = SerializationValue(json.get<int64_t>());
        return true;
    }
    if (json.is_number_float()) {
        *result = SerializationValue(json.get<double>());
        return true;
    }
    if (json.is_string()) {
        *result = SerializationValue(json.get<std::string>());
        return true;
    }
    if (json.is_array()) {
        return FromJsonArray(json, result);
    }
    if (json.is_object()) {
        return FromJsonObject(json, result);
    }
    if (json.is_null()) {
        *result = SerializationValue{};
        return true;
    }
    return false;
}

bool FromJsonArray(const Json& json, SerializationValue* result) {
    SerializationValue::Array array;
    array.reserve(json.size());
    for (const Json& child : json) {
        SerializationValue parsed_child;
        if (!FromJson(child, &parsed_child)) {
            return false;
        }
        array.push_back(std::move(parsed_child));
    }
    *result = SerializationValue(std::move(array));
    return true;
}

bool FromJsonObject(const Json& json, SerializationValue* result) {
    SerializationValue::Object object;
    for (auto it = json.begin(); it != json.end(); ++it) {
        SerializationValue parsed_child;
        if (!FromJson(it.value(), &parsed_child)) {
            return false;
        }
        object.emplace(it.key(), std::move(parsed_child));
    }
    *result = SerializationValue(std::move(object));
    return true;
}

std::string DumpJson(const Json& json, int indent = -1) {
    return json.dump(indent, ' ', false, Json::error_handler_t::replace);
}

bool ReadUint32(const Json& value, uint32_t* result) {
    if (!result || !value.is_number_integer()) {
        return false;
    }
    if (value.is_number_unsigned()) {
        const uint64_t parsed = value.get<uint64_t>();
        if (parsed > std::numeric_limits<uint32_t>::max()) {
            return false;
        }
        *result = static_cast<uint32_t>(parsed);
        return true;
    }
    const int64_t parsed = value.get<int64_t>();
    if (parsed < 0 ||
        parsed > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
        return false;
    }
    *result = static_cast<uint32_t>(parsed);
    return true;
}

std::string UtcTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &time);
#else
    gmtime_r(&time, &utc);
#endif
    std::ostringstream stream;
    stream << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return stream.str();
}

std::string Fnv1a64(std::string_view data) {
    uint64_t hash = 14695981039346656037ull;
    for (const unsigned char byte : data) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    std::ostringstream stream;
    stream << std::hex << std::setfill('0') << std::setw(16) << hash;
    return stream.str();
}

Json BuildEnvelope(
    const SaveSystemConfig& config,
    const SerializationValue& payload,
    const SaveCustomVersions& custom_versions) {
    Json envelope = Json::object();
    envelope["format"] = "leisure.save";
    envelope["format_version"] = 1;
    envelope["schema_version"] = config.current_schema_version;
    envelope["engine_version"] = config.engine_version;
    envelope["saved_at_utc"] = UtcTimestamp();
    envelope["custom_versions"] = custom_versions;
    envelope["payload"] = ToJson(payload);
    envelope["checksum_algorithm"] = "fnv1a64";
    envelope["checksum"] = Fnv1a64(DumpJson(envelope));
    return envelope;
}

SaveOperationResult WriteSafely(
    const SaveSystemConfig& config,
    const std::filesystem::path& path,
    const SerializationValue& payload,
    const SaveCustomVersions& custom_versions,
    SaveBackupMode backup_mode) {
    SaveOperationResult result;
    if (path.empty()) {
        result.error = "Save path is empty";
        return result;
    }
    std::error_code error;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            result.error =
                "Failed to create save directory: " + error.message();
            return result;
        }
    }
    error.clear();
    const bool target_exists = std::filesystem::exists(path, error);
    if (error) {
        result.error = "Failed to inspect save path: " + error.message();
        return result;
    }
    if (target_exists) {
        error.clear();
        if (std::filesystem::is_directory(path, error)) {
            result.error = "Save path points to a directory";
            return result;
        }
        if (error) {
            result.error = "Failed to inspect save path: " + error.message();
            return result;
        }
    }

    const std::filesystem::path temporary = WithSuffix(path, ".tmp");
    const std::filesystem::path backup = WithSuffix(path, ".bak");
    const std::string contents =
        DumpJson(BuildEnvelope(config, payload, custom_versions), 2);
    {
        std::ofstream stream(
            temporary, std::ios::binary | std::ios::trunc);
        if (!stream) {
            result.error = "Failed to open temporary save file";
            return result;
        }
        stream.write(contents.data(),
                     static_cast<std::streamsize>(contents.size()));
        stream.flush();
        if (!stream) {
            result.error = "Failed while writing temporary save file";
            stream.close();
            std::filesystem::remove(temporary, error);
            return result;
        }
    }

    error.clear();
    const bool had_existing = std::filesystem::exists(path, error);
    if (error) {
        result.error = "Failed to inspect save path: " + error.message();
        std::filesystem::remove(temporary, error);
        return result;
    }
    const bool rotate_backup = had_existing && config.keep_backup &&
        backup_mode == SaveBackupMode::Rotate;
    if (rotate_backup) {
        // A failed rename (for example, a Windows sharing violation) must
        // leave the existing backup available. Rename replaces a file in one step.
        std::filesystem::rename(path, backup, error);
        if (error) {
            result.error = "Failed to rotate save backup: " + error.message();
            std::filesystem::remove(temporary, error);
            return result;
        }
    }

    error.clear();
    std::filesystem::rename(temporary, path, error);
    if (error) {
        if (rotate_backup) {
            std::error_code restore_error;
            std::filesystem::rename(backup, path, restore_error);
        }
        result.error =
            "Failed to commit temporary save: " + error.message();
        return result;
    }
    result.success = true;
    return result;
}

bool ReadAndVerifySaveEnvelope(const std::filesystem::path& path,
                               Json* envelope_out, SaveLoadResult* result) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        result->error = "Save file does not exist or cannot be opened";
        return false;
    }
    std::ostringstream contents;
    contents << stream.rdbuf();
    Json envelope = Json::parse(contents.str(), nullptr, false);
    if (envelope.is_discarded()) {
        result->error = "Failed to parse save JSON";
        return false;
    }
    if (!envelope.is_object()) {
        result->error = "Unrecognized save file format";
        return false;
    }
    const auto format = envelope.find("format");
    const auto format_version = envelope.find("format_version");
    const auto payload = envelope.find("payload");
    const auto checksum = envelope.find("checksum");
    uint32_t parsed_format_version = 0;
    if (format == envelope.end() || !format->is_string() ||
        format->get<std::string>() != "leisure.save" ||
        format_version == envelope.end() ||
        !ReadUint32(*format_version, &parsed_format_version) ||
        parsed_format_version != 1 || payload == envelope.end() ||
        checksum == envelope.end() || !checksum->is_string()) {
        result->error = "Unrecognized save file format";
        return false;
    }
    const std::string expected = checksum->get<std::string>();
    envelope.erase("checksum");
    const std::string actual = Fnv1a64(DumpJson(envelope));
    if (actual != expected) {
        result->error = "Save checksum mismatch";
        return false;
    }

    *envelope_out = envelope;
    return true;
}

bool ReadSaveMetadata(const Json& envelope, SaveLoadResult* result) {
    const auto schema_version = envelope.find("schema_version");
    if (schema_version == envelope.end() ||
        !ReadUint32(*schema_version, &result->metadata.schema_version)) {
        result->error = "Save schema_version must be an unsigned 32-bit integer";
        return false;
    }
    const auto engine_version = envelope.find("engine_version");
    const auto saved_at = envelope.find("saved_at_utc");
    if (engine_version == envelope.end() || !engine_version->is_string() ||
        saved_at == envelope.end() || !saved_at->is_string()) {
        result->error = "Save metadata strings are missing or invalid";
        return false;
    }
    result->metadata.engine_version = engine_version->get<std::string>();
    result->metadata.saved_at_utc = saved_at->get<std::string>();

    if (const auto custom_versions = envelope.find("custom_versions");
        custom_versions != envelope.end()) {
        if (!custom_versions->is_object()) {
            result->error = "Save custom_versions must be an object";
            return false;
        }
        for (auto version = custom_versions->begin();
             version != custom_versions->end(); ++version) {
            uint32_t parsed_version = 0;
            if (!ReadUint32(version.value(), &parsed_version)) {
                result->error = "Save custom version must be an unsigned 32-bit integer: " +
                               version.key();
                return false;
            }
            result->metadata.custom_versions.emplace(
                version.key(), parsed_version);
        }
    }
    return true;
}

SaveLoadResult LoadSingle(const std::filesystem::path& path) {
    SaveLoadResult result;
    Json envelope;
    if (!ReadAndVerifySaveEnvelope(path, &envelope, &result)) {
        return result;
    }
    if (!ReadSaveMetadata(envelope, &result)) {
        return result;
    }
    if (!FromJson(*envelope.find("payload"), &result.payload)) {
        result.error = "Save payload contains an unsupported numeric value";
        return result;
    }
    result.success = true;
    return result;
}


}  // namespace

struct SaveSystem::Impl {
    SaveSystemConfig config;
    std::map<uint32_t, Migration> migrations;
    std::shared_ptr<std::mutex> write_mutex = std::make_shared<std::mutex>();
};

SaveSystem::SaveSystem(const SaveSystemConfig& config)
    : impl_(std::make_unique<Impl>()) {
    impl_->config = config;
    impl_->config.current_schema_version =
        std::max(1u, config.current_schema_version);
}

SaveSystem::~SaveSystem() = default;

void SaveSystem::RegisterMigration(
    uint32_t from_schema_version, Migration migration) {
    if (migration) {
        impl_->migrations[from_schema_version] = std::move(migration);
    }
}

SaveOperationResult SaveSystem::Save(
    const std::filesystem::path& path,
    const SerializationValue& payload,
    const SaveCustomVersions& custom_versions) const {
    return Save(path, payload, custom_versions, SaveBackupMode::Rotate);
}

SaveOperationResult SaveSystem::Save(
    const std::filesystem::path& path,
    const SerializationValue& payload,
    const SaveCustomVersions& custom_versions,
    SaveBackupMode backup_mode) const {
    std::scoped_lock lock(*impl_->write_mutex);
    return WriteSafely(
        impl_->config, path, payload, custom_versions, backup_mode);
}

std::future<SaveOperationResult> SaveSystem::SaveAsync(
    std::filesystem::path path, SerializationValue payload,
    SaveCustomVersions custom_versions) const {
    return SaveAsync(std::move(path), std::move(payload),
                     std::move(custom_versions), SaveBackupMode::Rotate);
}

std::future<SaveOperationResult> SaveSystem::SaveAsync(
    std::filesystem::path path, SerializationValue payload,
    SaveCustomVersions custom_versions, SaveBackupMode backup_mode) const {
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
    // Polling callers need a ready future, not a deferred operation.
    std::promise<SaveOperationResult> completed;
    completed.set_value(Save(path, payload, custom_versions, backup_mode));
    return completed.get_future();
#else
    const SaveSystemConfig config = impl_->config;
    std::shared_ptr<std::mutex> write_mutex = impl_->write_mutex;
    return std::async(
        std::launch::async,
        [config, backup_mode, path = std::move(path),
         payload = std::move(payload),
         custom_versions = std::move(custom_versions),
         write_mutex = std::move(write_mutex)]() {
            std::scoped_lock lock(*write_mutex);
            return WriteSafely(
                config, path, payload, custom_versions, backup_mode);
        });
#endif
}

SaveLoadResult SaveSystem::Load(
    const std::filesystem::path& path) const {
    SaveLoadResult result = LoadSingle(path);
    if (!result.success && impl_->config.keep_backup) {
        SaveLoadResult backup = LoadSingle(WithSuffix(path, ".bak"));
        if (backup.success) {
            result = std::move(backup);
            result.used_backup = true;
        }
    }
    if (!result.success) {
        return result;
    }
    if (result.metadata.schema_version >
        impl_->config.current_schema_version) {
        result.success = false;
        result.error =
            "Save was created by a newer schema version";
        return result;
    }
    while (result.metadata.schema_version <
           impl_->config.current_schema_version) {
        const uint32_t from = result.metadata.schema_version;
        const auto migration = impl_->migrations.find(from);
        if (migration == impl_->migrations.end()) {
            result.success = false;
            result.error =
                "Missing migration from schema version " +
                std::to_string(from);
            return result;
        }
        std::string migration_error;
        if (!migration->second(
                result.payload, result.metadata, &migration_error)) {
            result.success = false;
            result.error = migration_error.empty() ?
                "Save migration failed" : migration_error;
            return result;
        }
        result.metadata.schema_version = from + 1;
    }
    return result;
}

uint32_t SaveSystem::GetCurrentSchemaVersion() const {
    return impl_->config.current_schema_version;
}

}  // namespace leisure
