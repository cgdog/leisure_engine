#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace leisure {

class SerializationValue {
public:
    using Object = std::map<std::string, SerializationValue>;
    using Array = std::vector<SerializationValue>;

    enum class Type {
        Null,
        Boolean,
        Integer,
        Number,
        String,
        Object,
        Array,
    };

    SerializationValue() = default;
    SerializationValue(bool value);
    SerializationValue(int value);
    SerializationValue(int64_t value);
    SerializationValue(uint32_t value);
    SerializationValue(float value);
    SerializationValue(double value);
    SerializationValue(const char* value);
    SerializationValue(std::string value);
    SerializationValue(Object value);
    SerializationValue(Array value);

    static SerializationValue MakeObject();
    static SerializationValue MakeArray();

    Type GetType() const;
    bool IsNull() const;
    bool IsObject() const;
    bool IsArray() const;

    Object& AsObject();
    const Object& AsObject() const;
    Array& AsArray();
    const Array& AsArray() const;

    void Set(std::string key, SerializationValue value);
    bool Erase(std::string_view key);
    bool Contains(std::string_view key) const;
    SerializationValue* Find(std::string_view key);
    const SerializationValue* Find(std::string_view key) const;

    bool GetBoolean(bool fallback = false) const;
    int64_t GetInteger(int64_t fallback = 0) const;
    double GetNumber(double fallback = 0.0) const;
    std::string GetString(std::string fallback = {}) const;

    bool GetBoolean(
        std::string_view key, bool fallback = false) const;
    int64_t GetInteger(
        std::string_view key, int64_t fallback = 0) const;
    double GetNumber(
        std::string_view key, double fallback = 0.0) const;
    std::string GetString(
        std::string_view key, std::string fallback = {}) const;

private:
    using Storage = std::variant<
        std::monostate, bool, int64_t, double, std::string, Object, Array>;
    Storage storage_;
};

}  // namespace leisure
