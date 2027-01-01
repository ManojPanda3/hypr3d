#include "hypr3d/agent.hpp"
#include "hypr3d/io.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

using namespace hypr3d;

static int failures = 0;
#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            std::cerr << "FAIL line " << __LINE__ << ": " #cond << "\n";             \
            ++failures;                                                              \
        }                                                                            \
    } while (0)

static Json::Value parseOk(const std::string& text) {
    Json::Value value;
    std::string err;
    if (!Json::tryParse(text, value, err)) {
        std::cerr << "bad test json: " << err << " " << text << "\n";
        ++failures;
        return Json::Value::object();
    }
    return value;
}

static Json::Value callOk(Session& s, const std::string& tool, const Json::Value& args) {
    Json::Value out = s.call(tool, args);
    if (!out["ok"].asBool()) {
        std::cerr << "expected ok for " << tool << " " << args.dump() << " got "
                  << out.dump() << "\n";
        ++failures;
    }
    return out;
}

static Json::Value callOk(Session& s, const std::string& tool, const std::string& args) {
    return callOk(s, tool, parseOk(args));
}

static Json::Value callOk(Session& s, const std::string& tool, const char* args) {
    return callOk(s, tool, parseOk(args));
}

static Json::Value callErr(Session& s, const std::string& tool, const Json::Value& args,
                           const std::string& code) {
    Json::Value out = s.call(tool, args);
    if (out["ok"].asBool() || out["error"]["code"].asString() != code) {
        std::cerr << "expected error " << code << " for " << tool << " " << args.dump()
                  << " got " << out.dump() << "\n";
        ++failures;
    }
    return out;
}

static Json::Value callErr(Session& s, const std::string& tool, const char* args,
                           const char* code) {
    return callErr(s, tool, parseOk(args), std::string(code));
}

static Json::Value scriptArgs(const std::string& script) {
    Json::Value args = Json::Value::object();
    args.set("script", Json::Value::string(script));
    return args;
}

static std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

struct PngInfo {
    bool signature = false;
    uint32_t width = 0;
    uint32_t height = 0;
    int colorType = -1;
    int bitDepth = 0;
};

static PngInfo parsePng(const std::string& bytes) {
    PngInfo info;
    static const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (bytes.size() < 33 || std::memcmp(bytes.data(), sig, 8) != 0) return info;
    info.signature = true;
    auto be32 = [&](std::size_t off) {
        return (uint32_t(static_cast<unsigned char>(bytes[off])) << 24) |
               (uint32_t(static_cast<unsigned char>(bytes[off + 1])) << 16) |
               (uint32_t(static_cast<unsigned char>(bytes[off + 2])) << 8) |
               uint32_t(static_cast<unsigned char>(bytes[off + 3]));
    };
    info.width = be32(16);
    info.height = be32(20);
    info.bitDepth = static_cast<unsigned char>(bytes[24]);
    info.colorType = static_cast<unsigned char>(bytes[25]);
    return info;
}

static Json::Value parseGlbJson(const std::string& glb) {
    if (glb.size() < 20 || glb.compare(0, 4, "glTF") != 0) {
        std::cerr << "invalid glb header\n";
        ++failures;
        return Json::Value::object();
    }
    uint32_t version = 0, length = 0;
    std::memcpy(&version, glb.data() + 4, 4);
    std::memcpy(&length, glb.data() + 8, 4);
    if (version != 2 || length != glb.size()) {
        std::cerr << "invalid glb version or length\n";
        ++failures;
        return Json::Value::object();
    }
    const uint32_t jsonLen = static_cast<unsigned char>(glb[12]) |
        (uint32_t(static_cast<unsigned char>(glb[13])) << 8) |
        (uint32_t(static_cast<unsigned char>(glb[14])) << 16) |
        (uint32_t(static_cast<unsigned char>(glb[15])) << 24);
    if (static_cast<std::size_t>(20) + jsonLen > glb.size()) {
        std::cerr << "invalid glb json chunk length\n";
        ++failures;
        return Json::Value::object();
    }
    return parseOk(glb.substr(20, jsonLen));
}

static const Json::Value* nodeNamed(const Json::Value& gltf, const std::string& name) {
    const Json::Value* nodes = gltf.find("nodes");
    if (!nodes || !nodes->isArray()) return nullptr;
    for (const auto& node : nodes->asArray()) {
        if (node["name"].asString() == name) return &node;
    }
    return nullptr;
}

static bool nodeTranslation(const Json::Value& gltf, const std::string& name,
                            double& x, double& y, double& z) {
    const Json::Value* node = nodeNamed(gltf, name);
    if (!node) return false;
    const Json::Value* translation = node->find("translation");
    if (!translation) {
        x = y = z = 0.0;
        return true;
    }
    if (!translation->isArray() || translation->size() != 3) return false;
    const auto& values = translation->asArray();
    x = values[0].asNumber();
    y = values[1].asNumber();
    z = values[2].asNumber();
    return true;
}

static bool nodeOffsetIs(const Json::Value& gltf, const std::string& from,
                         const std::string& to, double x, double y, double z) {
    double fx = 0, fy = 0, fz = 0, tx = 0, ty = 0, tz = 0;
    if (!nodeTranslation(gltf, from, fx, fy, fz)) return false;
    if (!nodeTranslation(gltf, to, tx, ty, tz)) return false;
    return std::fabs((fx - tx) - x) <= 1e-6 &&
           std::fabs((fy - ty) - y) <= 1e-6 &&
           std::fabs((fz - tz) - z) <= 1e-6;
}

int main() {
    using namespace std::filesystem;
    const path root = temp_directory_path() / "hypr3d_agent_test";
    std::error_code ec;
    remove_all(root, ec);
    create_directories(root, ec);

    Json::Value defs = toolDefinitions();
    std::set<std::string> names;
    for (const auto& def : defs.asArray()) names.insert(def["name"].asString());
    CHECK(names.size() == 8);
    CHECK(names.count("create") && names.count("read") && names.count("update") &&
          names.count("delete") && names.count("run") && names.count("render") &&
          names.count("export") && names.count("spec"));
    CHECK(toolSchemaBytes() > 0 && toolSchemaBytes() <= 40000);

    Session s(root.string());
    {
        Json::Value defsSpec = callOk(s, "spec", "{}");
        CHECK(defsSpec["result"]["topics"].asArray().size() == 12);
        for (const char* topic : {"language", "selectors", "modifiers", "materials", "uv",
                                  "game", "render", "io", "limits", "stdlib", "grammar",
                                  "skill"}) {
            Json::Value r = callOk(s, "spec", std::string("{\"topic\":\"") + topic + "\"}");
            CHECK(r["result"]["content"].asString().size() > 20);
        }
    }

    callOk(s, "create", R"({"type":"material","name":"wood","args":{"base_color":"#aa8844","roughness":0.7}})");
    callOk(s, "create", R"({"type":"box","name":"crate","args":{"width":2,"depth":2,"height":1},"material":"wood"})");
    CHECK(s.document().objects.size() == 1);
    CHECK(s.document().objects.count("crate") == 1);
    CHECK(s.document().objects.at("crate").mesh.faces.size() == 6);
    CHECK(s.document().objects.at("crate").mesh.materials.size() == 1);

    callOk(s, "update", R"({"target":"crate","props":{"move":[0,0,0.5]}})");
    callOk(s, "update", R"({"target":"crate","ops":[{"op":"uv_box"},{"op":"add_modifier","modifier":"bevel","name":"b1","amount":0.05,"segments":1}]})");
    CHECK(!s.document().objects.at("crate").modifiers.modifiers.empty());

    {
        Json::Value r = callOk(s, "read", R"({"target":"crate"})");
        CHECK(r["result"]["state_hash"].asString().size() == 16);
        CHECK(r["result"]["stats"]["triangles"].asNumber() > 0);
    }

    {
        const std::string before = s.document().stateHash();
        const std::string script = R"(
w = 3
def twice(x) = x * 2
y = twice(2)
vals = [i * 2 for i in range(4) if i > 0]
arr = box(1, 1, 1, name="post")
arr | assign_material("wood")
flag = if y > 3 then 1 else 0
mod("array", name="repeat", count=3, offset=[1.5,0,0])
checkpoint("after_post")
)";
        callOk(s, "run", scriptArgs(script));
        CHECK(s.document().objects.count("post") == 1);
        CHECK(s.document().objects.at("post").modifiers.modifiers.size() == 1);
        CHECK(s.document().stateHash() != before);
    }

    {
        const std::string script = R"(
box(1, 1, 1, name="peg")
mod("mirror", target="peg", axis="x")
)";
        callOk(s, "run", scriptArgs(script));
        CHECK(s.document().objects.count("peg") == 1);
        CHECK(s.document().objects.at("peg").modifiers.modifiers.size() == 1);
    }

    {
        const std::string before = s.document().stateHash();
        callErr(s, "run", scriptArgs("box(1, 1, 1, name=\"ghost\")\nexpect(false, \"budget exceeded\")\n"),
                "ASSERTION_FAILED");
        CHECK(s.document().stateHash() == before);
        CHECK(s.document().objects.count("ghost") == 0);
        const std::string hashAfter = s.document().stateHash();
        callErr(s, "run", scriptArgs("box(\"broken\""), "PARSE_ERROR");
        CHECK(s.document().stateHash() == hashAfter);
        Json::Value parseErr = callErr(s, "run", scriptArgs("boxx(1,1,1)"), "UNKNOWN_OPERATION");
        CHECK(parseErr["error"]["line"].asNumber() >= 1);
        CHECK(!parseErr["error"]["suggestion"].asString().empty());
        CHECK(!parseErr["error"]["topic"].asString().empty());
        Json::Value syntaxErr = callErr(s, "run", scriptArgs("box(\"broken\""), "PARSE_ERROR");
        CHECK(!syntaxErr["error"]["topic"].asString().empty());
    }

    {
        const std::string script = R"(
base = box(2, 2, 1, name="vehicle_body")
base | assign_material("wood")
faces = select("vehicle_body", normal="+z")
faces | extrude(0.25)
faces2 = select("vehicle_body", normal="+z")
faces2 | inset(0.05)
select("vehicle_body", normal="+z") | uv_project(axis="x")
mod("bevel", target="vehicle_body", name="edge_bevel", amount=0.02, segments=1)
lod("vehicle_body", ratios=[0.5, 0.25])
crumb = box(0.1, 0.1, 0.1, name="vehicle_bolt")
crumb | move(1, 1, 1)
collision("vehicle_body", type="box")
expect(len(select("vehicle_body", faces=[0, 1])) == 2, "selection works")
)";
        const std::string before = s.document().stateHash();
        callOk(s, "run", scriptArgs(script));
        CHECK(s.document().stateHash() != before);
        CHECK(s.document().objects.count("vehicle_body") == 1);
        CHECK(s.document().objects.count("vehicle_body_lod_1") == 1);
    }

    {
        Json::Value r = callOk(s, "read", R"({"checks":true,"profile":"prop"})");
        const auto& findings = r["result"]["findings"].asArray();
        std::string prevEntity, prevRule;
        for (const auto& f : findings) {
            std::string entity = f["entity"].asString();
            std::string rule = f["rule"].asString();
            if (!prevEntity.empty()) {
                CHECK(entity > prevEntity || (entity == prevEntity && rule >= prevRule));
            }
            prevEntity = entity;
            prevRule = rule;
        }
    }

    {
        callOk(s, "create", R"({"type":"box","name":"child","args":{}})");
        callOk(s, "update", R"({"target":"child","props":{"parent":"crate"}})");
        CHECK(s.document().objects.at("child").parent == "crate");
        callOk(s, "delete", R"({"target":"crate"})");
        CHECK(s.document().objects.count("crate") == 0);
        CHECK(s.document().objects.at("child").parent.empty());
        callOk(s, "delete", R"({"target":"child"})");
    }

    {
        const std::string baseHash = s.document().stateHash();
        callOk(s, "run", R"({"command":"checkpoint","name":"cp1"})");
        callOk(s, "create", R"({"type":"box","name":"hist_a","args":{}})");
        const std::string afterA = s.document().stateHash();
        callOk(s, "create", R"({"type":"box","name":"hist_b","args":{}})");
        callOk(s, "run", R"({"command":"undo"})");
        CHECK(s.document().stateHash() == afterA);
        callOk(s, "run", R"({"command":"redo"})");
        CHECK(s.document().objects.count("hist_b") == 1);
        callOk(s, "run", R"({"command":"rollback","name":"cp1"})");
        CHECK(s.document().stateHash() == baseHash);
        callOk(s, "run", R"({"command":"reset"})");
        CHECK(s.document().objects.empty());
    }

    {
        callOk(s, "create", R"({"type":"material","name":"red","args":{"base_color":"#cc4422"}})");
        callOk(s, "create", R"({"type":"box","name":"rbox","args":{"width":1,"depth":1,"height":1},"material":"red"})");
        callOk(s, "update", R"({"target":"rbox","props":{"on":true}})");
        const std::set<std::string> modes = {"shaded", "clay", "wire", "uv", "normals", "material_id", "section"};
        std::set<std::string> hashes;
        for (const auto& mode : modes) {
            Json::Value r = callOk(s, "render",
                std::string("{\"path\":\"renders/") + mode + ".png\",\"size\":64,\"mode\":\"" + mode + "\",\"view\":\"iso\"}");
            CHECK(r["result"]["backend"].asString() == "cpu");
            CHECK(r["result"]["stats"]["backend"].asString() == "cpu");
            PngInfo info = parsePng(readFile(root / "renders" / (mode + ".png")));
            CHECK(info.signature && info.width == 64 && info.height == 64 && info.bitDepth == 8 && info.colorType == 6);
            hashes.insert(r["result"]["hash"].asString());
        }
        CHECK(hashes.size() == modes.size());
        for (const char* view : {"quad", "front", "back", "left", "right", "top", "bottom", "iso"}) {
            Json::Value r = callOk(s, "render",
                std::string("{\"path\":\"renders/view_") + view + ".png\",\"size\":64,\"view\":\"" + view + "\"}");
            CHECK(r["ok"].asBool());
        }
        callOk(s, "render", R"({"path":"renders/persp.png","size":64,"perspective":true,"transparent":true,"target":"rbox"})");
        Json::Value noSection = callOk(s, "render", R"({"path":"renders/nosection.png","size":64,"mode":"shaded"})");
        Json::Value section = callOk(s, "render", R"({"path":"renders/section2.png","size":64,"mode":"section","section_axis":"z","section_pos":0.5})");
        CHECK(noSection["result"]["hash"].asString() != section["result"]["hash"].asString());
    }

    {
        callOk(s, "export", R"({"format":"glb","path":"out/model.glb"})");
        const std::string glb = readFile(root / "out" / "model.glb");
        CHECK(glb.size() > 20);
        CHECK(glb.substr(0, 4) == "glTF");
        uint32_t version = 0, length = 0;
        std::memcpy(&version, glb.data() + 4, 4);
        std::memcpy(&length, glb.data() + 8, 4);
        CHECK(version == 2 && length == glb.size());
        const uint32_t jsonLen = static_cast<unsigned char>(glb[12]) |
            (uint32_t(static_cast<unsigned char>(glb[13])) << 8) |
            (uint32_t(static_cast<unsigned char>(glb[14])) << 16) |
            (uint32_t(static_cast<unsigned char>(glb[15])) << 24);
        Json::Value gltf = parseOk(glb.substr(20, jsonLen));
        CHECK(gltf.find("meshes") && gltf.find("nodes") && gltf.find("accessors") &&
              gltf.find("bufferViews") && gltf.find("buffers"));

        callOk(s, "export", R"({"format":"gltf","path":"out/model.gltf"})");
        Json::Value gltfJson = parseOk(readFile(root / "out" / "model.gltf"));
        CHECK(gltfJson.find("meshes") != nullptr);

        callOk(s, "export", R"({"format":"obj","path":"out/model.obj"})");
        const std::string obj = readFile(root / "out" / "model.obj");
        CHECK(obj.find("v ") != std::string::npos || obj.rfind("v ", 0) == 0);
        CHECK(obj.find("vt ") != std::string::npos && obj.find("vn ") != std::string::npos &&
              obj.find("f ") != std::string::npos);

        callOk(s, "export", R"({"format":"stl","path":"out/model.stl"})");
        const std::string stl = readFile(root / "out" / "model.stl");
        CHECK(stl.size() > 84);

        callOk(s, "export", R"({"format":"stl_ascii","path":"out/model_ascii.stl"})");
        CHECK(readFile(root / "out" / "model_ascii.stl").rfind("solid", 0) == 0);

        const std::string beforeNative = s.document().stateHash();
        callOk(s, "export", R"({"format":"native","path":"out/model.hypr3d"})");
        Session loaded((root / "out").string());
        callOk(loaded, "create", R"({"source":"model.hypr3d"})");
        CHECK(loaded.document().stateHash() == beforeNative);

        Session imported(root.string());
        callOk(imported, "create", R"({"source":"out/model.obj"})");
        CHECK(imported.document().objects.size() >= 1);

        {
            std::ofstream uvFile(root / "nouv.obj");
            uvFile << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
            uvFile.close();
            Session uvless(root.string());
            callOk(uvless, "create", R"({"source":"nouv.obj"})");
            Json::Value checks = callOk(uvless, "read", R"({"checks":true})");
            bool missingUv = false;
            for (const auto& finding : checks["result"]["findings"].asArray()) {
                if (finding["rule"].asString() == "missing_uv") missingUv = true;
            }
            CHECK(missingUv);
            callOk(uvless, "run", scriptArgs("subdivide(target=\"obj\", cuts=1)\ninset(target=\"obj\", amount=0.2)\ntriangulate(target=\"obj\")"));
            checks = callOk(uvless, "read", R"({"checks":true})");
            missingUv = false;
            for (const auto& finding : checks["result"]["findings"].asArray()) {
                if (finding["rule"].asString() == "missing_uv") missingUv = true;
            }
            CHECK(missingUv);
            callOk(uvless, "run", scriptArgs("uv_project(target=\"obj\", mode=\"box\")"));
            checks = callOk(uvless, "read", R"({"checks":true})");
            missingUv = false;
            for (const auto& finding : checks["result"]["findings"].asArray()) {
                if (finding["rule"].asString() == "missing_uv") missingUv = true;
            }
            CHECK(!missingUv);
        }

        callErr(s, "export", R"({"format":"glb","path":"../outside.glb"})", "IO_ERROR");
        callErr(s, "render", R"({"path":"/etc/hypr3d-outside.png"})", "IO_ERROR");
        callErr(s, "create", R"({"source":"../outside.obj"})", "IO_ERROR");
    }

    {
        callErr(s, "create", R"({"type":"box","bogus":1})", "INVALID_REQUEST");
        callErr(s, "read", R"({"checks":"yes"})", "INVALID_REQUEST");
        callErr(s, "render", R"({"path":"x.png","size":8})", "INVALID_REQUEST");
    }

    {
        const path instRoot = root / "inst";
        create_directories(instRoot, ec);
        Session inst(instRoot.string());
        callOk(inst, "run", scriptArgs(R"(
box(1, 1, 1, name="proto")
inst("copy_a", "proto", position=[2, 0, 0])
inst("copy_b", "proto", position=[0, 3, 0])
inst("copy_c", "proto", position=[1, 2, 4])
)"));

        callOk(inst, "export", R"({"format":"glb","path":"default.glb"})");
        Json::Value shared = parseGlbJson(readFile(instRoot / "default.glb"));
        CHECK(shared.find("meshes") && shared["meshes"].asArray().size() == 1);
        const Json::Value* nodes = shared.find("nodes");
        CHECK(nodes && nodes->isArray() && nodes->asArray().size() == 4);
        if (nodes && nodes->isArray() && nodes->asArray().size() == 4) {
            const Json::Value* proto = nodeNamed(shared, "proto");
            CHECK(proto != nullptr);
            if (proto) {
                CHECK(proto->find("mesh") && proto->find("mesh")->asNumber() == 0);
            }
            for (const char* name : {"copy_a", "copy_b", "copy_c"}) {
                const Json::Value* node = nodeNamed(shared, name);
                CHECK(node != nullptr);
                if (node) {
                    CHECK(node->find("mesh") && node->find("mesh")->asNumber() == 0);
                }
            }
            CHECK(nodeOffsetIs(shared, "proto", "copy_a", -2, 0, 0));
            CHECK(nodeOffsetIs(shared, "copy_b", "copy_a", -2, 0, -3));
            CHECK(nodeOffsetIs(shared, "copy_c", "copy_a", -1, 4, -2));
        }

        callOk(inst, "export",
               R"({"format":"glb","path":"noinst.glb","instance":false})");
        Json::Value separate = parseGlbJson(readFile(instRoot / "noinst.glb"));
        CHECK(separate.find("meshes") && separate["meshes"].asArray().size() == 4);
        const Json::Value* separateNodes = separate.find("nodes");
        CHECK(separateNodes && separateNodes->isArray() &&
              separateNodes->asArray().size() == 4);
        if (separateNodes && separateNodes->isArray()) {
            std::set<int> meshIndices;
            for (const auto& node : separateNodes->asArray()) {
                CHECK(node.find("translation") == nullptr);
                const Json::Value* mesh = node.find("mesh");
                if (mesh) meshIndices.insert(static_cast<int>(mesh->asNumber()));
            }
            CHECK(meshIndices.size() == 4);
        }

        callOk(inst, "export",
               R"({"format":"glb","path":"zup.glb","y_up":false,"instance":true})");
        Json::Value zup = parseGlbJson(readFile(instRoot / "zup.glb"));
        CHECK(zup.find("meshes") && zup["meshes"].asArray().size() == 1);
        CHECK(nodeOffsetIs(zup, "proto", "copy_a", -2, 0, 0));
        CHECK(nodeOffsetIs(zup, "copy_b", "copy_a", -2, 3, 0));
        CHECK(nodeOffsetIs(zup, "copy_c", "copy_a", -1, 2, 4));
    }

    {
        // GLB export deduplicates corners and uses 16-bit indices for small meshes.
        const path glbRoot = root / "glbcheck";
        create_directories(glbRoot, ec);
        Session glbScene(glbRoot.string());
        callOk(glbScene, "run", scriptArgs(R"(
material("mat", color="#ff0000")
sphere("ball", 1, 16, 8)
smooth("ball")
assign_material(target="ball", material="mat")
)"));
        callOk(glbScene, "export", R"({"format":"glb","path":"ball.glb"})");
        Json::Value ball = parseGlbJson(readFile(glbRoot / "ball.glb"));
        const Json::Value* meshes = ball.find("meshes");
        const Json::Value* accessors = ball.find("accessors");
        CHECK(meshes && accessors && meshes->asArray().size() == 1);
        if (meshes && accessors && meshes->asArray().size() == 1) {
            const Json::Value* prims = meshes->asArray()[0].find("primitives");
            CHECK(prims && prims->asArray().size() == 1);
            if (prims && prims->asArray().size() == 1) {
                const Json::Value& prim = prims->asArray()[0];
                const Json::Value* pos = prim.find("attributes")->find("POSITION");
                const Json::Value* idx = prim.find("indices");
                CHECK(pos && idx && pos->isNumber() && idx->isNumber());
                if (pos && idx && pos->isNumber() && idx->isNumber()) {
                    const int posCount = static_cast<int>(
                        accessors->asArray()[static_cast<std::size_t>(pos->asNumber())]["count"].asNumber());
                    const int idxCount = static_cast<int>(
                        accessors->asArray()[static_cast<std::size_t>(idx->asNumber())]["count"].asNumber());
                    const int comp = static_cast<int>(
                        accessors->asArray()[static_cast<std::size_t>(idx->asNumber())]["componentType"].asNumber());
                    CHECK(posCount == 151);
                    CHECK(idxCount == 672);
                    CHECK(posCount * 2 < idxCount);
                    CHECK(comp == 5123);
                }
            }
        }
    }

    if (failures != 0) {
        std::cerr << failures << " agent test failures\n";
        return 1;
    }
    std::cout << "agent tests passed\n";
    return 0;
}
