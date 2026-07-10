#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace leisure {

/** JSON-compatible recursive value used by SaveSystem and serializers. */
class SerializationValue {
public:
    /** Ordered string-keyed object representation. */
    using Object = std::map<std::string, SerializationValue>;
    /** Ordered value-array representation. */
    using Array = std::vector<SerializationValue>;

    /** Runtime type stored by a SerializationValue. */
    enum class Type {
        Null,
        Boolean,
        Integer,
        Number,
        String,
        Object,
        Array,
    };

    /** Creates a null value. */
    SerializationValue() = default;
    /** Creates a Boolean value. */
    SerializationValue(bool value);
    /** Creates an Integer value. */
    SerializationValue(int value);
    SerializationValue(int64_t value);
    SerializationValue(uint32_t value);
    SerializationValue(float value);
    SerializationValue(double value);
    SerializationValue(const char* value);
    SerializationValue(std::string value);
    SerializationValue(Object value);
    SerializationValue(Array value);

    /** Creates an empty object value. */
    static SerializationValue MakeObject();
    /** Creates an empty array value. */
    static SerializationValue MakeArray();

    /** Returns the currently stored runtime type. */
    Type GetType() const;
    bool IsNull() const;
    bool IsObject() const;
    bool IsArray() const;

    /** Returns mutable object storage; throws if type is not Object. */
    Object& AsObject();
    /** Returns object storage; throws if type is not Object. */
    const Object& AsObject() const;
    /** Returns mutable array storage; throws if type is not Array. */
    Array& AsArray();
    /** Returns array storage; throws if type is not Array. */
    const Array& AsArray() const;

    /** Inserts or replaces a member; converts this value to Object. */
    void Set(std::string key, SerializationValue value);
    /** Removes an object member and reports whether it existed. */
    bool Erase(std::string_view key);
    /** Returns whether an object member exists. */
    bool Contains(std::string_view key) const;
    /** Returns a mutable object member, or nullptr. */
    SerializationValue* Find(std::string_view key);
    /** Returns an object member, or nullptr. */
    const SerializationValue* Find(std::string_view key) const;

    /** Reads this value as Boolean or returns fallback. */
    bool GetBoolean(bool fallback = false) const;
    /** Reads this value as Integer or returns fallback. */
    int64_t GetInteger(int64_t fallback = 0) const;
    /** Reads numeric content as double or returns fallback. */
    double GetNumber(double fallback = 0.0) const;
    /** Reads this value as String or returns fallback. */
    std::string GetString(std::string fallback = {}) const;

    /** Reads a Boolean object member or returns fallback. */
    bool GetBoolean(
        std::string_view key, bool fallback = false) const;
    /** Reads an Integer object member or returns fallback. */
    int64_t GetInteger(
        std::string_view key, int64_t fallback = 0) const;
    /** Reads a numeric object member or returns fallback. */
    double GetNumber(
        std::string_view key, double fallback = 0.0) const;
    /** Reads a String object member or returns fallback. */
    std::string GetString(
        std::string_view key, std::string fallback = {}) const;

private:
    using Storage = std::variant<
        std::monostate, bool, int64_t, double, std::string, Object, Array>;
    Storage storage_;
};

}  // namespace leisure
