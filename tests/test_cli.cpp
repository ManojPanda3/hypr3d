#include "hypr3d/json.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace hypr3d;

static int failures = 0;
#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            std::cerr << "FAIL line " << __LINE__ << ": " #cond << "\n";             \
            ++failures;                                                              \
        }                                                                            \
    } while (0)

struct ProcResult {
    int code = -1;
    std::string out;
    std::string err;
};

static void writeAll(int fd, const std::string& text) {
    std::size_t pos = 0;
    while (pos < text.size()) {
        const ssize_t n = ::write(fd, text.data() + pos, text.size() - pos);
        if (n <= 0) return;
        pos += static_cast<std::size_t>(n);
    }
}

static std::string readAll(int fd) {
    std::string out;
    char buf[8192];
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        out.append(buf, static_cast<std::size_t>(n));
    }
    return out;
}

static ProcResult run(const std::string& exe, const std::vector<std::string>& args,
                      const std::string& input = "") {
    int inPipe[2];
    int outPipe[2];
    int errPipe[2];
    if (::pipe(inPipe) || ::pipe(outPipe) || ::pipe(errPipe)) return {};
    const pid_t pid = ::fork();
    if (pid == 0) {
        ::dup2(inPipe[0], STDIN_FILENO);
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::dup2(errPipe[1], STDERR_FILENO);
        ::close(inPipe[0]);
        ::close(inPipe[1]);
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(exe.c_str()));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execv(exe.c_str(), argv.data());
        _exit(127);
    }
    ::close(inPipe[0]);
    ::close(outPipe[1]);
    ::close(errPipe[1]);
    if (!input.empty()) writeAll(inPipe[1], input);
    ::close(inPipe[1]);
    ProcResult r;
    r.out = readAll(outPipe[0]);
    r.err = readAll(errPipe[0]);
    ::close(outPipe[0]);
    ::close(errPipe[0]);
    int status = 0;
    ::waitpid(pid, &status, 0);
    r.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
}

static Json::Value parseOk(const std::string& text) {
    Json::Value v;
    std::string err;
    if (!Json::tryParse(text, v, err)) {
        std::cerr << "bad json output: " << err << " :: " << text << "\n";
        ++failures;
        return Json::Value::object();
    }
    return v;
}

static std::string hashOf(const Json::Value& envelope) {
    return envelope["result"]["stats"]["state_hash"].asString();
}

static std::size_t countOf(const Json::Value& readEnv) {
    return readEnv["result"]["objects"].size();
}

static std::vector<Json::Value> mcp(const std::string& exe, const std::string& root,
                                    const std::vector<Json::Value>& messages) {
    std::string input;
    for (const auto& m : messages) input += m.dump() + "\n";
    ProcResult r = run(exe, {"--root", root, "mcp"}, input);
    CHECK(r.code == 0);
    std::vector<Json::Value> lines;
    std::size_t start = 0;
    while (start < r.out.size()) {
        const std::size_t eol = r.out.find('\n', start);
        const std::string line = r.out.substr(start, eol == std::string::npos ? std::string::npos : eol - start);
        if (!line.empty()) lines.push_back(parseOk(line));
        if (eol == std::string::npos) break;
        start = eol + 1;
    }
    return lines;
}

static Json::Value req(int id, const std::string& method, const std::string& paramsJson = "") {
    Json::Value msg = parseOk("{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) +
                              ",\"method\":" + Json::Value::string(method).dump() +
                              (paramsJson.empty() ? std::string() : ",\"params\":" + paramsJson) + "}");
    return msg;
}

static Json::Value toolMsg(int id, const std::string& name, const std::string& argsJson) {
    return req(id, "tools/call",
               "{\"name\":" + Json::Value::string(name).dump() + ",\"arguments\":" + argsJson + "}");
}

static Json::Value toolEnvelope(const Json::Value& line) {
    const Json::Value& content = line["result"]["content"];
    if (!content.isArray() || content.size() == 0) return Json::Value::object();
    return parseOk(content[0]["text"].asString());
}

static Json::Value notifyInitialized() {
    return parseOk("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}");
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: test_cli <hypr3d-exe>\n";
        return 2;
    }
    const std::string exe = argv[1];
    char tmpl[] = "/tmp/hypr3d_cli_XXXXXX";
    char* tmp = ::mkdtemp(tmpl);
    if (!tmp) return 2;
    const std::filesystem::path base(tmp);
    const std::string root1 = (base / "r1").string();
    const std::string root2 = (base / "r2").string();
    const std::string root3 = (base / "r3").string();
    std::filesystem::create_directories(root1);
    std::filesystem::create_directories(root2);
    std::filesystem::create_directories(root3);

    // Tool catalogue and CLI help.
    {
        ProcResult r = run(exe, {"tools"});
        CHECK(r.code == 0);
        Json::Value v = parseOk(r.out);
        CHECK(v["schema_bytes"].asNumber() > 0 && v["schema_bytes"].asNumber() <= 40000);
        std::string names;
        for (const auto& t : v["tools"].asArray()) names += t["name"].asString() + ",";
        CHECK(names == "create,read,update,delete,run,render,export,spec,");
    }
    {
        ProcResult r = run(exe, {"help"});
        CHECK(r.code == 0);
        CHECK(r.out.find("Usage:") != std::string::npos);
        CHECK(r.out.find("Human commands:") != std::string::npos);
        CHECK(!r.out.empty() && r.out[0] != '{');
        ProcResult h = run(exe, {"--help"});
        CHECK(h.code == 0);
        CHECK(h.out.find("Usage:") != std::string::npos);
        ProcResult v = run(exe, {"version"});
        CHECK(v.code == 0);
        CHECK(v.out.find("hypr3d 0.1.0") != std::string::npos);
    }

    // CLI and MCP parity for a deterministic script.
    const std::string createScript =
        "material(\"paint\", base_color=\"#336699\")\n"
        "box(2,2,2,name=\"box\") | on() | assign_material(\"paint\")\n";
    const std::string scriptArgs = "{\"script\":" + Json::Value::string(createScript).dump() + "}";
    {
        ProcResult cli = run(exe, {"--root", root1, "run", scriptArgs});
        CHECK(cli.code == 0);
        const std::string cliHash = hashOf(parseOk(cli.out));
        CHECK(!cliHash.empty());
        auto lines = mcp(exe, root1, {req(1, "initialize", "{}"), notifyInitialized(),
                                       toolMsg(2, "run", scriptArgs),
                                       toolMsg(3, "read", "{}")});
        CHECK(lines.size() == 3);
        if (lines.size() == 3) {
            Json::Value runEnv = toolEnvelope(lines[1]);
            CHECK(runEnv["ok"].asBool());
            CHECK(hashOf(runEnv) == cliHash);
            Json::Value readEnv = toolEnvelope(lines[2]);
            CHECK(readEnv["result"]["state_hash"].asString() == cliHash);
            CHECK(countOf(readEnv) == 1);
            if (countOf(readEnv) == 1) {
                CHECK(readEnv["result"]["objects"][0]["name"].asString() == "box");
            }
        }
    }

    // MCP workflow: render, export, native reload, path traversal rejection.
    {
        auto lines = mcp(exe, root2, {
            req(1, "initialize", "{}"),
            notifyInitialized(),
            toolMsg(2, "run", scriptArgs),
            toolMsg(3, "render", R"({"path":"out/view.png","view":"iso","mode":"shaded","size":64})"),
            toolMsg(4, "export", R"({"format":"glb","path":"out/m.glb"})"),
            toolMsg(5, "export", R"({"format":"native","path":"out/m.hypr3d"})"),
            toolMsg(6, "export", R"({"format":"glb","path":"../escape.glb"})"),
            req(7, "unknown/method", "{}"),
        });
        CHECK(lines.size() == 7);
        if (lines.size() == 7) {
            Json::Value runEnv = toolEnvelope(lines[1]);
            CHECK(runEnv["ok"].asBool());
            CHECK(toolEnvelope(lines[2])["ok"].asBool());
            CHECK(toolEnvelope(lines[3])["ok"].asBool());
            CHECK(toolEnvelope(lines[4])["ok"].asBool());
            Json::Value traversal = toolEnvelope(lines[5]);
            CHECK(!traversal["ok"].asBool());
            CHECK(traversal["error"]["code"].asString() == "IO_ERROR");
            CHECK(lines[6]["error"]["code"].asNumber() == -32601);
        }
        const std::string root2b = (base / "r2b").string();
        std::filesystem::create_directories(root2b);
        std::filesystem::copy_file(root2 + "/out/m.hypr3d", root2b + "/m.hypr3d");
        auto reloadLines = mcp(exe, root2b, {
            req(1, "initialize", "{}"),
            notifyInitialized(),
            toolMsg(2, "create", R"({"source":"m.hypr3d"})"),
            toolMsg(3, "read", "{}"),
        });
        CHECK(reloadLines.size() == 3);
        if (reloadLines.size() == 3) {
            const std::string before = toolEnvelope(lines[1])["result"]["stats"]["state_hash"].asString();
            Json::Value reloaded = toolEnvelope(reloadLines[2]);
            CHECK(reloaded["result"]["state_hash"].asString() == before);
            CHECK(countOf(reloaded) == 1);
        }
        std::ifstream png(root2 + "/out/view.png", std::ios::binary);
        std::string sig(8, '\0');
        png.read(sig.data(), 8);
        CHECK(sig == std::string("\x89PNG\r\n\x1a\n", 8));
        std::ifstream glb(root2 + "/out/m.glb", std::ios::binary);
        std::string magic(4, '\0');
        glb.read(magic.data(), 4);
        CHECK(magic == "glTF");
    }

    // History and transactional behavior within a persistent MCP session.
    {
        const std::string boxA = R"({"type":"box","name":"A","args":{"width":1,"depth":1,"height":1}})";
        const std::string boxB = R"({"type":"box","name":"B","args":{"width":1,"depth":1,"height":1}})";
        auto lines = mcp(exe, root3, {
            req(1, "initialize", "{}"),
            notifyInitialized(),
            toolMsg(2, "create", boxA),
            toolMsg(3, "read", "{}"),
            toolMsg(4, "create", boxB),
            toolMsg(5, "read", "{}"),
            toolMsg(6, "run", R"({"command":"undo"})"),
            toolMsg(7, "read", "{}"),
            toolMsg(8, "run", R"({"command":"redo"})"),
            toolMsg(9, "read", "{}"),
            toolMsg(10, "run", R"({"script":"checkpoint(\"c\")\nA | move(2,0,0)\n"})"),
            toolMsg(11, "read", "{}"),
            toolMsg(12, "run", R"({"command":"rollback","name":"c"})"),
            toolMsg(13, "read", "{}"),
            toolMsg(14, "run", R"({"script":"expect(false, \"fail\")\n"})"),
            toolMsg(15, "read", "{}"),
            toolMsg(16, "run", R"({"command":"reset"})"),
            toolMsg(17, "read", "{}"),
        });
        CHECK(lines.size() == 17);
        if (lines.size() == 17) {
            const std::string hA = hashOf(toolEnvelope(lines[1]));
            const std::string hAB = hashOf(toolEnvelope(lines[3]));
            CHECK(!hA.empty() && hA != hAB);
            CHECK(toolEnvelope(lines[2])["result"]["state_hash"].asString() == hA);
            CHECK(countOf(toolEnvelope(lines[2])) == 1);
            CHECK(toolEnvelope(lines[4])["result"]["state_hash"].asString() == hAB);
            CHECK(toolEnvelope(lines[6])["result"]["state_hash"].asString() == hA);
            CHECK(countOf(toolEnvelope(lines[6])) == 1);
            CHECK(toolEnvelope(lines[8])["result"]["state_hash"].asString() == hAB);
            CHECK(toolEnvelope(lines[9])["ok"].asBool());
            CHECK(toolEnvelope(lines[10])["result"]["state_hash"].asString() != hAB);
            CHECK(toolEnvelope(lines[12])["result"]["state_hash"].asString() == hAB);
            Json::Value bad = toolEnvelope(lines[13]);
            CHECK(!bad["ok"].asBool() && bad["error"]["code"].asString() == "ASSERTION_FAILED");
            CHECK(toolEnvelope(lines[14])["result"]["state_hash"].asString() == hAB);
            CHECK(toolEnvelope(lines[15])["ok"].asBool());
            CHECK(countOf(toolEnvelope(lines[16])) == 0);
        }
    }

    // Human-friendly CLI workflow: run, inspect, check, render, view, export.
    {
        const std::string humanRoot = (base / "human").string();
        std::filesystem::create_directories(humanRoot);
        {
            std::ofstream script(humanRoot + "/scene.hypr");
            script << "material(\"ground\", base_color=\"#4b5a45\", roughness=0.9)\n"
                   << "material(\"wood\", base_color=\"#b07a45\", roughness=0.65)\n"
                   << "material(\"metal\", base_color=\"#8f9aa8\", roughness=0.25, metallic=0.85)\n"
                   << "base = box(4, 4, 0.25, name=\"ground\")\n"
                   << "base | assign_material(\"ground\")\n"
                   << "base | move(0, 0, 0.125)\n"
                   << "body = box(1.8, 1.4, 1.0, name=\"crate\")\n"
                   << "body | assign_material(\"wood\")\n"
                   << "body | move(0, 0, 0.5)\n"
                   << "cap = box(0.6, 0.6, 0.25, name=\"cap\")\n"
                   << "cap | assign_material(\"metal\")\n"
                   << "cap | move(1.2, 0, 0.125)\n";
        }
        ProcResult r = run(exe, {"--root", humanRoot, "run", "scene.hypr", "-o", "out/scene.hypr3d"});
        CHECK(r.code == 0);
        CHECK(r.out.find("Ran scene.hypr") != std::string::npos);
        CHECK(r.out.find("out/scene.hypr3d") != std::string::npos);
        CHECK(std::filesystem::exists(humanRoot + "/out/scene.hypr3d"));

        ProcResult render = run(exe, {"--root", humanRoot, "render", "out/scene.hypr3d",
                                      "-o", "out/shot.png", "--size", "64", "--view", "iso"});
        CHECK(render.code == 0);
        CHECK(render.out.find("Rendered out/shot.png") != std::string::npos);
        CHECK(render.out.find("64x64") != std::string::npos);
        {
            std::ifstream png(humanRoot + "/out/shot.png", std::ios::binary);
            std::string sig(8, '\0');
            png.read(sig.data(), 8);
            CHECK(sig == std::string("\x89PNG\r\n\x1a\n", 8));
        }

        ProcResult defaultRender = run(exe, {"--root", humanRoot, "render", "out/scene.hypr3d",
                                              "-o", "out/default.png", "--view", "iso"});
        CHECK(defaultRender.code == 0);
        CHECK(defaultRender.out.find("Rendered out/default.png") != std::string::npos);
        CHECK(defaultRender.out.find("256x256") != std::string::npos);

        ProcResult view = run(exe, {"--root", humanRoot, "view", "out/scene.hypr3d",
                                    "-o", "out/scene.html", "--title", "Demo crate"});
        CHECK(view.code == 0);
        CHECK(view.out.find("Wrote out/scene.html") != std::string::npos);
        {
            std::ifstream html(humanRoot + "/out/scene.html", std::ios::binary);
            std::string content((std::istreambuf_iterator<char>(html)),
                                std::istreambuf_iterator<char>());
            CHECK(content.size() > 1000);
            CHECK(content.find("Demo crate") != std::string::npos);
            CHECK(content.find("<canvas") != std::string::npos);
            CHECK(content.find("data:image/png;base64,") != std::string::npos);
        }

        ProcResult exp = run(exe, {"--root", humanRoot, "export", "out/scene.hypr3d", "out/scene.glb"});
        CHECK(exp.code == 0);
        CHECK(exp.out.find("Exported out/scene.glb") != std::string::npos);
        {
            std::ifstream glb(humanRoot + "/out/scene.glb", std::ios::binary);
            std::string magic(4, '\0');
            glb.read(magic.data(), 4);
            CHECK(magic == "glTF");
        }

        ProcResult studio = run(exe, {"--root", humanRoot, "render", "out/scene.hypr3d",
                                      "-o", "out/studio.png", "--size", "512",
                                      "--view", "iso", "--bg", "studio", "--no-smooth"});
        CHECK(studio.code == 0);
        CHECK(studio.out.find("Rendered out/studio.png") != std::string::npos);
        CHECK(studio.out.find("512x512") != std::string::npos);
        {
            std::ifstream pngFile(humanRoot + "/out/studio.png", std::ios::binary);
            std::string png((std::istreambuf_iterator<char>(pngFile)),
                            std::istreambuf_iterator<char>());
            CHECK(png.size() >= 33);
            CHECK(png.compare(0, 8, std::string("\x89PNG\r\n\x1a\n", 8)) == 0);
            auto be32 = [&](std::size_t off) {
                return (uint32_t(static_cast<unsigned char>(png[off])) << 24) |
                       (uint32_t(static_cast<unsigned char>(png[off + 1])) << 16) |
                       (uint32_t(static_cast<unsigned char>(png[off + 2])) << 8) |
                       uint32_t(static_cast<unsigned char>(png[off + 3]));
            };
            if (png.size() >= 33) {
                CHECK(be32(16) == 512 && be32(20) == 512);
            }
            std::string idat;
            std::size_t pos = 8;
            while (pos + 12 <= png.size()) {
                const uint32_t len = be32(pos);
                const std::string type = png.substr(pos + 4, 4);
                if (pos + 12 + len > png.size()) {
                    CHECK(false);
                    break;
                }
                if (type == "IDAT") idat.append(png, pos + 8, len);
                pos += 12 + len;
                if (type == "IEND") break;
            }
            CHECK(idat.size() >= 2);
            if (idat.size() >= 2) {
                const unsigned int cmf = static_cast<unsigned char>(idat[0]);
                const unsigned int flg = static_cast<unsigned char>(idat[1]);
                CHECK((cmf & 0x0f) == 8);  // deflate compression method
                CHECK(((cmf << 8) | flg) % 31 == 0);
            }
            const std::size_t rawBytes = 512u * 512u * 3u;
            CHECK(png.size() < rawBytes / 4u);
            CHECK(idat.size() < rawBytes / 4u);
        }

        ProcResult expZup = run(exe, {"--root", humanRoot, "export", "out/scene.hypr3d",
                                      "out/scene_zup.glb", "--z-up", "--no-instance"});
        CHECK(expZup.code == 0);
        CHECK(expZup.out.find("Exported out/scene_zup.glb") != std::string::npos);
        {
            std::ifstream glb(humanRoot + "/out/scene_zup.glb", std::ios::binary);
            std::string magic(4, '\0');
            glb.read(magic.data(), 4);
            CHECK(magic == "glTF");
        }

        ProcResult inspect = run(exe, {"--root", humanRoot, "inspect", "out/scene.hypr3d"});
        CHECK(inspect.code == 0);
        CHECK(inspect.out.find("File: out/scene.hypr3d") != std::string::npos);
        CHECK(inspect.out.find("Objects (3)") != std::string::npos);
        CHECK(inspect.out.find("Materials (3)") != std::string::npos);
        ProcResult inspectJson = run(exe, {"--root", humanRoot, "inspect", "out/scene.hypr3d", "--json"});
        CHECK(inspectJson.code == 0);
        CHECK(parseOk(inspectJson.out)["ok"].asBool());

        ProcResult check = run(exe, {"--root", humanRoot, "check", "out/scene.hypr3d"});
        CHECK(check.code == 0);
        ProcResult checkJson = run(exe, {"--root", humanRoot, "check", "out/scene.hypr3d", "--json"});
        CHECK(checkJson.code == 0);
        CHECK(parseOk(checkJson.out)["ok"].asBool());

        ProcResult bad = run(exe, {"--root", humanRoot, "run", "scene.hypr", "--bogus"});
        CHECK(bad.code == 2);

        ProcResult list = run(exe, {"spec", "--list"});
        CHECK(list.code == 0);
        CHECK(list.out.find("language") != std::string::npos);
        ProcResult spec = run(exe, {"spec", "language"});
        CHECK(spec.code == 0);
        CHECK(spec.out.size() > 30);
        CHECK(spec.out.find("Hypr") != std::string::npos || spec.out.find("hypr") != std::string::npos);
        CHECK(!spec.out.empty() && spec.out[0] != '{');
    }

    // Spec topics are all available through CLI.
    {
        for (const char* topic : {"language", "selectors", "modifiers", "materials", "uv",
                                  "game", "render", "io", "limits", "stdlib", "grammar", "skill"}) {
            ProcResult r = run(exe, {"spec", std::string("{\"topic\":\"") + topic + "\"}"});
            CHECK(r.code == 0);
            CHECK(r.out.size() > 30);
        }
    }

    std::error_code ec;
    std::filesystem::remove_all(base, ec);
    if (failures) {
        std::cerr << failures << " CLI test failure(s)\n";
        return 1;
    }
    std::cout << "cli tests passed\n";
    return 0;
}
