// FILE REMOVER: PERMANENT RECURSIVE DELETION WITHOUT THE RECYCLE BIN
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace kshred::file_remover {

struct Failure {
    std::wstring path;
    std::wstring message;
};

struct Result {
    std::size_t files = 0;
    std::size_t directories = 0;
    std::vector<Failure> failures;
};

bool remove(const std::wstring& full_path, Result& result, int depth = 0);
void retry_failures(Result& result);

}  // namespace kshred::file_remover
