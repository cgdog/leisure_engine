#include "leisure/serialization/save_system.h"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <system_error>
#include <utility>

#include <json.hpp>

namespace leisure {
namespace {

using Json = nlohmann::json;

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

SerializationValue FromJson(const Json& json) {
    if (json.is_boolean()) {
        return SerializationValue(json.get<bool>());
    }
    if (json.is_number_integer() || json.is_number_unsigned()) {
        return SerializationValue(json.get<int64_t>());
    }
    if (json.is_number_float()) {
        return SerializationValue(json.get<double>());
    }
    if (json.is_string()) {
        return SerializationValue(json.get<std::string>());
    }
    if (json.is_array()) {
        SerializationValue::Array array;
        array.reserve(json.size());
        for (const Json& child : json) {
            array.push_back(FromJson(child));
        }
        return SerializationValue(std::move(array));
    }
    if (json.is_object()) {
        SerializationValue::Object object;
        for (auto it = json.begin(); it != json.end(); ++it) {
            object.emplace(it.key(), FromJson(it.value()));
        }
        return SerializationValue(std::move(object));
    }
    return {};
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
    envelope["checksum"] = Fnv1a64(envelope.dump());
    return envelope;
}

SaveOperationResult WriteSafely(
    const SaveSystemConfig& config,
    const std::filesystem::path& path,
    const SerializationValue& payload,
    const SaveCustomVersions& custom_versions) {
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

    const std::filesystem::path temporary =
        std::filesystem::path(path.string() + ".tmp");
    const std::filesystem::path backup =
        std::filesystem::path(path.string() + ".bak");
    const std::string contents =
        BuildEnvelope(config, payload, custom_versions).dump(2);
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

    const bool had_existing = std::filesystem::exists(path);
    if (had_existing) {
        if (config.keep_backup) {
            std::filesystem::remove(backup, error);
            error.clear();
            std::filesystem::rename(path, backup, error);
            if (error) {
                result.error =
                    "Failed to rotate save backup: " + error.message();
                std::filesystem::remove(temporary, error);
                return result;
            }
        } else {
            std::filesystem::remove(path, error);
            if (error) {
                result.error =
                    "Failed to replace old save: " + error.message();
                std::filesystem::remove(temporary, error);
                return result;
            }
        }
    }

    error.clear();
    std::filesystem::rename(temporary, path, error);
    if (error) {
        if (config.keep_backup && had_existing) {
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

SaveLoadResult LoadSingle(const std::filesystem::path& path) {
    SaveLoadResult result;
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        result.error = "Save file does not exist or cannot be opened";
        return result;
    }
    std::ostringstream contents;
    contents << stream.rdbuf();
    try {
        Json envelope = Json::parse(contents.str());
        if (envelope.value("format", "") != "leisure.save" ||
            envelope.value("format_version", 0) != 1 ||
            !envelope.contains("payload") ||
            !envelope.contains("checksum")) {
            result.error = "Unrecognized save file format";
            return result;
        }
        const std::string expected =
            envelope.at("checksum").get<std::string>();
        envelope.erase("checksum");
        const std::string actual = Fnv1a64(envelope.dump());
        if (actual != expected) {
            result.error = "Save checksum mismatch";
            return result;
        }
        result.metadata.schema_version =
            envelope.value("schema_version", 0u);
        result.metadata.engine_version =
            envelope.value("engine_version", "");
        result.metadata.saved_at_utc =
            envelope.value("saved_at_utc", "");
        if (envelope.contains("custom_versions")) {
            result.metadata.custom_versions =
                envelope.at("custom_versions").get<SaveCustomVersions>();
        }
        result.payload = FromJson(envelope.at("payload"));
        result.success = true;
    } catch (const std::exception& exception) {
        result.error =
            std::string("Failed to parse save: ") + exception.what();
    }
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
    std::scoped_lock lock(*impl_->write_mutex);
    return WriteSafely(
        impl_->config, path, payload, custom_versions);
}

std::future<SaveOperationResult> SaveSystem::SaveAsync(
    std::filesystem::path path, SerializationValue payload,
    SaveCustomVersions custom_versions) const {
    const SaveSystemConfig config = impl_->config;
    std::shared_ptr<std::mutex> write_mutex = impl_->write_mutex;
    return std::async(
        std::launch::async,
        [config, path = std::move(path),
         payload = std::move(payload),
         custom_versions = std::move(custom_versions),
         write_mutex = std::move(write_mutex)]() {
            std::scoped_lock lock(*write_mutex);
            return WriteSafely(
                config, path, payload, custom_versions);
        });
}

SaveLoadResult SaveSystem::Load(
    const std::filesystem::path& path) const {
    SaveLoadResult result = LoadSingle(path);
    if (!result.success && impl_->config.keep_backup) {
        SaveLoadResult backup =
            LoadSingle(std::filesystem::path(path.string() + ".bak"));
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
