#include "hypr3d/util.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

namespace hypr3d {

namespace {

std::filesystem::path normalizeLexical(const std::filesystem::path& path) {
    std::filesystem::path normalized = path.lexically_normal();
    if (normalized.filename().empty() && normalized.has_parent_path()) {
        const std::filesystem::path parent = normalized.parent_path();
        if (parent != normalized) normalized = parent;
    }
    return normalized;
}

bool isWithinRoot(const std::filesystem::path& root,
                  const std::filesystem::path& candidate) {
    auto rootIt = root.begin();
    auto candidateIt = candidate.begin();
    for (; rootIt != root.end(); ++rootIt, ++candidateIt) {
        if (candidateIt == candidate.end() || *candidateIt != *rootIt) {
            return false;
        }
    }
    for (; candidateIt != candidate.end(); ++candidateIt) {
        if (*candidateIt == "..") return false;
    }
    return true;
}

}  // namespace

bool resolveConfinedPath(const std::string& root,
                         const std::string& input,
                         std::string& outPath,
                         std::string& error) {
    error.clear();
    if (root.empty()) {
        error = "root path is empty";
        return false;
    }
    if (input.empty()) {
        error = "input path is empty";
        return false;
    }
    if (input.find('\0') != std::string::npos) {
        error = "path contains a NUL byte";
        return false;
    }
    std::error_code ec;
    std::filesystem::path rootPath = std::filesystem::absolute(root, ec);
    if (ec) {
        error = "cannot resolve root path: " + ec.message();
        return false;
    }
    rootPath = normalizeLexical(rootPath);
    rootPath = std::filesystem::weakly_canonical(rootPath, ec);
    if (ec) {
        error = "cannot resolve root path: " + ec.message();
        return false;
    }
    rootPath = normalizeLexical(rootPath);

    const std::filesystem::path inputPath(input);
    std::filesystem::path candidate =
        inputPath.is_absolute() ? inputPath : (rootPath / inputPath);
    std::filesystem::path resolved =
        std::filesystem::weakly_canonical(candidate, ec);
    if (ec) {
        error = "cannot resolve path: " + ec.message();
        return false;
    }
    resolved = normalizeLexical(resolved);

    if (!isWithinRoot(rootPath, resolved)) {
        error = "path escapes session root: " + input;
        return false;
    }
    outPath = resolved.string();
    return true;
}

bool atomicWriteFile(const std::string& path,
                     const std::string& data,
                     std::string& error) {
    error.clear();
    if (path.empty()) {
        error = "output path is empty";
        return false;
    }
    if (path.find('\0') != std::string::npos) {
        error = "path contains a NUL byte";
        return false;
    }
    const std::filesystem::path target(path);
    const std::filesystem::path parent = target.parent_path();
    std::error_code ec;
    std::filesystem::path parentDir;
    if (parent.empty()) {
        parentDir = std::filesystem::current_path(ec);
        if (ec) {
            error = "cannot resolve current directory: " + ec.message();
            return false;
        }
    } else {
        std::filesystem::path parentAbs = std::filesystem::absolute(parent, ec);
        if (ec) {
            error = "cannot resolve output directory: " + ec.message();
            return false;
        }
        const std::filesystem::path parentLexical =
            normalizeLexical(parentAbs);
        std::filesystem::path canonicalParent =
            std::filesystem::weakly_canonical(parentAbs, ec);
        if (ec) {
            error = "cannot resolve output directory: " + ec.message();
            return false;
        }
        canonicalParent = normalizeLexical(canonicalParent);
        if (canonicalParent != parentLexical) {
            error = "output parent path traverses a symbolic link: " +
                    parent.string();
            return false;
        }
        std::filesystem::create_directories(canonicalParent, ec);
        if (ec) {
            error = "failed to create directory '" + canonicalParent.string() +
                    "': " + ec.message();
            return false;
        }
        std::filesystem::path verified =
            std::filesystem::weakly_canonical(canonicalParent, ec);
        if (ec || normalizeLexical(verified) != canonicalParent) {
            error = "output parent path changed while creating directory: " +
                    parent.string();
            return false;
        }
        parentDir = std::move(canonicalParent);
    }
    const std::string filename = target.filename().string();
    if (filename.empty()) {
        error = "output path has no filename: " + path;
        return false;
    }
    const std::filesystem::path targetPath = parentDir / filename;

    static std::atomic<unsigned long long> sequence{0};
    const auto stamp = static_cast<unsigned long long>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::path tempPath;
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto ticket = sequence.fetch_add(1);
        std::filesystem::path candidate =
            parentDir / (filename + ".tmp." + std::to_string(stamp) + "." +
                         std::to_string(ticket));
        std::error_code existsEc;
        if (!std::filesystem::exists(candidate, existsEc)) {
            tempPath = std::move(candidate);
            break;
        }
    }
    if (tempPath.empty()) {
        error = "failed to allocate a temporary file name for " + path;
        return false;
    }

    {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            error = "failed to open temporary file '" + tempPath.string() + "'";
            return false;
        }
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.close();
        if (!out) {
            std::error_code removeEc;
            std::filesystem::remove(tempPath, removeEc);
            error = "failed to write temporary file '" + tempPath.string() + "'";
            return false;
        }
    }

    std::error_code renameEc;
    std::filesystem::rename(tempPath, targetPath, renameEc);
    if (renameEc) {
        std::error_code removeEc;
        std::filesystem::remove(tempPath, removeEc);
        error = "failed to rename temporary file to '" + targetPath.string() +
                "': " + renameEc.message();
        return false;
    }
    return true;
}

std::string fnv1a64Hex(const std::string& data) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char byte : data) {
        hash ^= static_cast<std::uint64_t>(byte);
        hash *= 1099511628211ULL;
    }
    static constexpr char HEX[] = "0123456789abcdef";
    std::string result(16, '0');
    for (std::size_t i = 0; i < 16; ++i) {
        const std::size_t index = 15 - i;
        result[index] = HEX[hash & 0xFULL];
        hash >>= 4;
    }
    return result;
}

std::string formatFloat6(double v) {
    if (!std::isfinite(v)) {
        if (std::isnan(v)) return "nan";
        return v < 0 ? "-inf" : "inf";
    }
    if (v == 0.0) return "0.000000";
    char buffer[512];
    auto result = std::to_chars(buffer, buffer + sizeof(buffer), v,
                                std::chars_format::fixed, 6);
    if (result.ec != std::errc()) return "0.000000";
    return std::string(buffer, result.ptr);
}

std::string base64Encode(const std::string& bytes) {
    static constexpr char TABLE[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((bytes.size() + 2) / 3) * 4);
    std::size_t i = 0;
    while (i + 3 <= bytes.size()) {
        const auto b0 = static_cast<unsigned char>(bytes[i]);
        const auto b1 = static_cast<unsigned char>(bytes[i + 1]);
        const auto b2 = static_cast<unsigned char>(bytes[i + 2]);
        out.push_back(TABLE[b0 >> 2]);
        out.push_back(TABLE[((b0 & 0x03) << 4) | (b1 >> 4)]);
        out.push_back(TABLE[((b1 & 0x0F) << 2) | (b2 >> 6)]);
        out.push_back(TABLE[b2 & 0x3F]);
        i += 3;
    }
    const std::size_t remaining = bytes.size() - i;
    if (remaining == 1) {
        const auto b0 = static_cast<unsigned char>(bytes[i]);
        out.push_back(TABLE[b0 >> 2]);
        out.push_back(TABLE[(b0 & 0x03) << 4]);
        out += "==";
    } else if (remaining == 2) {
        const auto b0 = static_cast<unsigned char>(bytes[i]);
        const auto b1 = static_cast<unsigned char>(bytes[i + 1]);
        out.push_back(TABLE[b0 >> 2]);
        out.push_back(TABLE[((b0 & 0x03) << 4) | (b1 >> 4)]);
        out.push_back(TABLE[(b1 & 0x0F) << 2]);
        out.push_back('=');
    }
    return out;
}

double unitScaleFactor(const std::string& unit) {
    if (unit == "mm") return 0.001;
    if (unit == "cm") return 0.01;
    if (unit == "m") return 1.0;
    if (unit == "in") return 0.0254;
    if (unit == "ft") return 0.3048;
    return 1.0;
}

int levenshteinDistance(const std::string& a, const std::string& b) {
    const std::size_t n = a.size();
    const std::size_t m = b.size();
    std::vector<int> previous(m + 1);
    std::vector<int> current(m + 1);
    for (std::size_t j = 0; j <= m; ++j) {
        previous[j] = static_cast<int>(j);
    }
    for (std::size_t i = 1; i <= n; ++i) {
        current[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= m; ++j) {
            const int substitution =
                a[i - 1] == b[j - 1] ? 0 : 1;
            current[j] = std::min({previous[j] + 1,
                                   current[j - 1] + 1,
                                   previous[j - 1] + substitution});
        }
        std::swap(previous, current);
    }
    return previous[m];
}

}  // namespace hypr3d
