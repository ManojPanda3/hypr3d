#pragma once

#include <cstddef>
#include <string>

namespace hypr3d {

inline constexpr std::size_t MAX_STATEMENTS_PER_CALL = 10000;
inline constexpr std::size_t MAX_FACES_PER_OBJECT = 500000;
inline constexpr std::size_t MAX_LIST_ITEMS = 10000;
inline constexpr std::size_t MAX_MACRO_DEPTH = 32;
inline constexpr int EVAL_TIMEOUT_SECONDS = 10;
inline constexpr std::size_t ALLOCATION_BUDGET_BYTES = 512ULL * 1024ULL * 1024ULL;
inline constexpr std::size_t SCHEMA_BUDGET_BYTES = 40000;

/// Resolves input relative to root and ensures the normalized absolute result
/// stays within root. Does not require the path to exist.
bool resolveConfinedPath(const std::string& root,
                         const std::string& input,
                         std::string& outPath,
                         std::string& error);

/// Writes data to path atomically via a temporary file in the same directory.
/// Creates missing parent directories and removes the temporary file on failure.
bool atomicWriteFile(const std::string& path,
                     const std::string& data,
                     std::string& error);

/// Returns the 64-bit FNV-1a hash of data as 16 lowercase hex characters.
std::string fnv1a64Hex(const std::string& data);

/// Formats a floating point value with exactly six fractional digits.
std::string formatFloat6(double v);

/// Encodes raw bytes as standard Base64 with padding.
std::string base64Encode(const std::string& bytes);

/// Returns the metres-per-unit scale for mm, cm, m, in, and ft.
double unitScaleFactor(const std::string& unit);

/// Returns the Levenshtein edit distance between two strings.
int levenshteinDistance(const std::string& a, const std::string& b);

}  // namespace hypr3d
