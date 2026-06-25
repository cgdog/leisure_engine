#include "leisure/serialization/serialization_value.h"

#include <utility>

namespace leisure {

SerializationValue::SerializationValue(bool value) : storage_(value) {}

SerializationValue::SerializationValue(int value)
    : storage_(static_cast<int64_t>(value)) {}

SerializationValue::SerializationValue(int64_t value) : storage_(value) {}

SerializationValue::SerializationValue(uint32_t value)
    : storage_(static_cast<int64_t>(value)) {}

SerializationValue::SerializationValue(float value)
    : storage_(static_cast<double>(value)) {}

SerializationValue::SerializationValue(double value) : storage_(value) {}

SerializationValue::SerializationValue(const char* value)
    : storage_(std::string(value ? value : "")) {}

SerializationValue::SerializationValue(std::string value)
    : storage_(std::move(value)) {}

SerializationValue::SerializationValue(Object value)
    : storage_(std::move(value)) {}

SerializationValue::SerializationValue(Array value)
    : storage_(std::move(value)) {}

SerializationValue SerializationValue::MakeObject() {
    return SerializationValue(Object{});
}

SerializationValue SerializationValue::MakeArray() {
    return SerializationValue(Array{});
}

SerializationValue::Type SerializationValue::GetType() const {
    return static_cast<Type>(storage_.index());
}

bool SerializationValue::IsNull() const {
    return std::holds_alternative<std::monostate>(storage_);
}

bool SerializationValue::IsObject() const {
    return std::holds_alternative<Object>(storage_);
}

bool SerializationValue::IsArray() const {
    return std::holds_alternative<Array>(storage_);
}

SerializationValue::Object& SerializationValue::AsObject() {
    if (!IsObject()) {
        storage_ = Object{};
    }
    return std::get<Object>(storage_);
}

const SerializationValue::Object& SerializationValue::AsObject() const {
    static const Object empty;
    const Object* object = std::get_if<Object>(&storage_);
    return object ? *object : empty;
}

SerializationValue::Array& SerializationValue::AsArray() {
    if (!IsArray()) {
        storage_ = Array{};
    }
    return std::get<Array>(storage_);
}

const SerializationValue::Array& SerializationValue::AsArray() const {
    static const Array empty;
    const Array* array = std::get_if<Array>(&storage_);
    return array ? *array : empty;
}

void SerializationValue::Set(
    std::string key, SerializationValue value) {
    AsObject()[std::move(key)] = std::move(value);
}

bool SerializationValue::Erase(std::string_view key) {
    if (!IsObject()) {
        return false;
    }
    return AsObject().erase(std::string(key)) > 0;
}

bool SerializationValue::Contains(std::string_view key) const {
    return Find(key) != nullptr;
}

SerializationValue* SerializationValue::Find(std::string_view key) {
    if (!IsObject()) {
        return nullptr;
    }
    auto it = AsObject().find(std::string(key));
    return it != AsObject().end() ? &it->second : nullptr;
}

const SerializationValue* SerializationValue::Find(
    std::string_view key) const {
    if (!IsObject()) {
        return nullptr;
    }
    const auto& object = AsObject();
    auto it = object.find(std::string(key));
    return it != object.end() ? &it->second : nullptr;
}

bool SerializationValue::GetBoolean(bool fallback) const {
    const bool* value = std::get_if<bool>(&storage_);
    return value ? *value : fallback;
}

int64_t SerializationValue::GetInteger(int64_t fallback) const {
    if (const int64_t* value = std::get_if<int64_t>(&storage_)) {
        return *value;
    }
    if (const double* value = std::get_if<double>(&storage_)) {
        return static_cast<int64_t>(*value);
    }
    return fallback;
}

double SerializationValue::GetNumber(double fallback) const {
    if (const double* value = std::get_if<double>(&storage_)) {
        return *value;
    }
    if (const int64_t* value = std::get_if<int64_t>(&storage_)) {
        return static_cast<double>(*value);
    }
    return fallback;
}

std::string SerializationValue::GetString(std::string fallback) const {
    const std::string* value = std::get_if<std::string>(&storage_);
    return value ? *value : std::move(fallback);
}

bool SerializationValue::GetBoolean(
    std::string_view key, bool fallback) const {
    const SerializationValue* value = Find(key);
    return value ? value->GetBoolean(fallback) : fallback;
}

int64_t SerializationValue::GetInteger(
    std::string_view key, int64_t fallback) const {
    const SerializationValue* value = Find(key);
    return value ? value->GetInteger(fallback) : fallback;
}

double SerializationValue::GetNumber(
    std::string_view key, double fallback) const {
    const SerializationValue* value = Find(key);
    return value ? value->GetNumber(fallback) : fallback;
}

std::string SerializationValue::GetString(
    std::string_view key, std::string fallback) const {
    const SerializationValue* value = Find(key);
    return value ? value->GetString(std::move(fallback)) :
        std::move(fallback);
}

}  // namespace leisure
