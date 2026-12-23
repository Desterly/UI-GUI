// Small helpers around the json-c library.

#pragma once

#include "json.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

// Read-only helpers over json-c. Every accessor accepts a null or mistyped value and returns an
// empty result, so protocol code can walk optional fields without checking each level.
namespace json {

// A parsed document that frees itself.
using Document = std::unique_ptr<json_object, decltype(&json_object_put)>;

// Null if the text is not valid JSON.
inline Document parse(const std::string& text)
{
    return {json_tokener_parse(text.c_str()), json_object_put};
}

// Reads a file. Null if it is missing or not valid.
inline Document load(const std::string& path)
{
    return {json_object_from_file(path.c_str()), json_object_put};
}

// The value under a key.
inline json_object* get(json_object* object, const char* key)
{
    json_object* value = nullptr;
    json_object_object_get_ex(object, key, &value);
    return value;
}

// The length of an array. 0 for anything else.
inline std::size_t size(json_object* array)
{
    return json_object_is_type(array, json_type_array) ? json_object_array_length(array) : 0;
}

// One entry of an array. Null past its end.
inline json_object* at(json_object* array, std::size_t index)
{
    return index < size(array) ? json_object_array_get_idx(array, index) : nullptr;
}

// The value of a string.
inline std::string text(json_object* value)
{
    return json_object_is_type(value, json_type_string) ? json_object_get_string(value) : "";
}

// Integers count as numbers too. Infinity and NaN do not.
inline std::optional<double> number(json_object* value)
{
    if (!json_object_is_type(value, json_type_int) && !json_object_is_type(value, json_type_double)) return {};
    const double result = json_object_get_double(value);
    return std::isfinite(result) ? std::optional<double>{result} : std::nullopt;
}

// Rounds to the nearest integer. Values outside +/-1e9 are treated as invalid.
inline std::optional<int> integer(json_object* value, double scale = 1)
{
    const auto result = number(value);
    if (!result || std::abs(*result * scale) > 1e9) return {};
    return static_cast<int>(std::lround(*result * scale));
}

// A boolean, or a number where 0 means no.
inline std::optional<bool> flag(json_object* value)
{
    if (json_object_is_type(value, json_type_boolean) || json_object_is_type(value, json_type_int)) {
        return json_object_get_boolean(value) != 0;
    }
    return {};
}

// Adds a value to an object. The object takes ownership of it.
inline void put(json_object* object, const char* key, json_object* value)
{
    json_object_object_add(object, key, value);
}

inline void put(json_object* object, const char* key, int value)
{
    json_object_object_add(object, key, json_object_new_int(value));
}

inline void put(json_object* object, const char* key, double value)
{
    json_object_object_add(object, key, json_object_new_double(value));
}

inline void put(json_object* object, const char* key, const std::string& value)
{
    json_object_object_add(object, key, json_object_new_string_len(value.data(), static_cast<int>(value.size())));
}

inline void put(json_object* object, const char* key, const char* value)
{
    json_object_object_add(object, key, json_object_new_string(value));
}

// Builds {"key": value, ...}. The caller, or the request it is passed to, owns the result.
template<class... Rest>
json_object* object(Rest&&... pairs)
{
    auto* result = json_object_new_object();
    const auto add = [result](auto&& self, const char* key, auto&& value, auto&&... rest) -> void {
        put(result, key, value);
        if constexpr (sizeof...(rest) > 0) self(self, rest...);
    };
    if constexpr (sizeof...(pairs) > 0) add(add, pairs...);
    return result;
}

}
