// PATH GUARD: VALIDATE AND CANONICALIZE TARGET PATHS BEFORE ANY DESTRUCTIVE ACTION
#pragma once

#include <string>

namespace kshred::path_guard {

enum class PrepareStatus {
    Ok,
    Invalid,
    Protected,
    RuleViolation,
};

struct PathInfo {
    std::wstring original;
    std::wstring display;
    std::wstring full;
    std::wstring canonical;
    bool exists = false;
    bool is_directory = false;
};

std::wstring lowercase(std::wstring value);
std::wstring strip_device_prefix(std::wstring value);
bool is_protected_text(const std::wstring& value);
bool is_within(const std::wstring& base, const std::wstring& candidate);

PrepareStatus prepare(const std::wstring& input, PathInfo& out, std::wstring& error);

}  // namespace kshred::path_guard
