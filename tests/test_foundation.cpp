#include "hypr3d/json.hpp"
#include "hypr3d/util.hpp"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>

namespace {

void testJson() {
    using namespace hypr3d;
    const Json::Value value = Json::parse(R"({
        "z": 1,
        "a": [true, false, null, "x\n\u00e9\ud83d\ude00"],
        "n": -12.5e2
    })");
    assert(value.isObject());
    assert(value["z"].asNumber() == 1.0);
    assert(value.at("n").asNumber() == -1250.0);
    assert(value["a"].asArray().size() == 4);
    assert(value["a"][3].asString() == std::string("x\n\xC3\xA9\xF0\x9F\x98\x80"));

    const std::string compact = value.dump();
    assert(compact.rfind("{\"a\":[", 0) == 0);
    assert(compact.find("\"n\":-1250") != std::string::npos);
    assert(compact.find("\"z\":1") != std::string::npos);
    assert(Json::parse(compact).dump() == compact);

    const std::string text = "\"\\u00e9\"";
    assert(Json::parse(text).asString() == "\xC3\xA9");

    Json::Value roundTrip = Json::parse("0.1");
    assert(Json::parse(roundTrip.dump()).asNumber() == 0.1);

    bool failed = false;
    try {
        Json::parse("{\n  \"a\": 1,\n  \"b\": }\n");
    } catch (const Json::ParseError& error) {
        failed = true;
        assert(error.line == 3);
        assert(error.column == 8);
    }
    assert(failed);

    Json::Value parsed;
    std::string error;
    assert(!Json::tryParse("[1,]", parsed, error));
    assert(error.find("column") != std::string::npos);
    assert(!Json::tryParse("01", parsed, error));
    assert(!Json::tryParse("\"\\ud800\"", parsed, error));

    Json::Value nonFinite = Json::Value::number(std::numeric_limits<double>::infinity());
    bool threw = false;
    try {
        nonFinite.dump();
    } catch (const std::exception&) {
        threw = true;
    }
    assert(threw);
}

void testHashAndFormatting() {
    using namespace hypr3d;
    assert(fnv1a64Hex("") == "cbf29ce484222325");
    assert(fnv1a64Hex("a") == "af63dc4c8601ec8c");
    assert(formatFloat6(0.0) == "0.000000");
    assert(formatFloat6(-0.0) == "0.000000");
    assert(formatFloat6(1.25) == "1.250000");
    assert(formatFloat6(-2.0 / 3.0) == "-0.666667");
    assert(base64Encode("") == "");
    assert(base64Encode("f") == "Zg==");
    assert(base64Encode("fo") == "Zm8=");
    assert(base64Encode("foo") == "Zm9v");
    assert(unitScaleFactor("mm") == 0.001);
    assert(unitScaleFactor("cm") == 0.01);
    assert(unitScaleFactor("m") == 1.0);
    assert(unitScaleFactor("in") == 0.0254);
    assert(unitScaleFactor("ft") == 0.3048);
    assert(levenshteinDistance("kitten", "sitting") == 3);
    assert(levenshteinDistance("", "abc") == 3);
}

void testPathsAndAtomicWrite() {
    using namespace hypr3d;
    const std::filesystem::path rawRoot =
        std::filesystem::temp_directory_path() / "hypr3d_foundation_test";
    std::error_code ec;
    std::filesystem::remove_all(rawRoot, ec);
    std::filesystem::create_directories(rawRoot, ec);
    const std::filesystem::path root =
        std::filesystem::weakly_canonical(rawRoot, ec);

    const std::filesystem::path outside = root.parent_path() / "hypr3d_outside";
    std::filesystem::create_directories(outside, ec);

    std::string resolved;
    std::string error;
    assert(resolveConfinedPath(root.string(), "out/model.glb", resolved, error));
    assert(std::filesystem::path(resolved) == root / "out" / "model.glb");
    assert(!resolveConfinedPath(root.string(), "../escape.txt", resolved, error));
    assert(!resolveConfinedPath(root.string(), outside.string(), resolved, error));
    assert(!resolveConfinedPath(root.string(),
                                (outside / "escape.txt").string(), resolved, error));

    std::filesystem::create_directory_symlink(outside, root / "link", ec);
    if (!ec) {
        assert(!resolveConfinedPath(root.string(), "link/file.txt", resolved, error));
        assert(!atomicWriteFile((root / "link" / "file.txt").string(), "nope", error));
    }

    const std::filesystem::path target = root / "nested" / "dir" / "file.json";
    const bool wrote = atomicWriteFile(target.string(), std::string("{\"ok\":true}\0", 12), error);
    if (!wrote) std::cerr << "[foundation] atomicWriteFile failed: " << error << "\n";
    assert(wrote);
    assert(std::filesystem::exists(target));
    std::ifstream in(target, std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    assert(content == std::string("{\"ok\":true}\0", 12));

    for (const auto& entry : std::filesystem::directory_iterator(target.parent_path())) {
        assert(entry.path().filename().string().find(".tmp.") == std::string::npos);
    }
    std::filesystem::remove_all(root, ec);
    std::filesystem::remove_all(outside, ec);
}

}  // namespace

int main() {
    try {
        std::cerr << "[foundation] json\n" << std::flush;
        testJson();
        std::cerr << "[foundation] hash\n" << std::flush;
        testHashAndFormatting();
        std::cerr << "[foundation] paths\n" << std::flush;
        testPathsAndAtomicWrite();
    } catch (const std::exception& error) {
        std::cerr << "[foundation] exception: " << error.what() << "\n";
        return 1;
    }
    std::cout << "Foundation tests passed.\n";
    return 0;
}
