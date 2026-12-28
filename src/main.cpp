#include "hypr3d/agent.hpp"
#include "hypr3d/hypr3d.hpp"
#include "hypr3d/io.hpp"
#include "hypr3d/json.hpp"
#include "hypr3d/util.hpp"
#include "hypr3d/validate.hpp"
#include "hypr3d/viewer.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

using hypr3d::Json::Value;

constexpr const char* kVersion = "0.1.0";

hypr3d::Json::Value cliError(const std::string& code, const std::string& message) {
    Value out = Value::object();
    out.set("ok", Value::boolean(false));
    Value err = Value::object();
    err.set("code", Value::string(code));
    err.set("message", Value::string(message));
    out.set("error", err);
    return out;
}

std::string generalHelp() {
    return
        "hypr3d " + std::string(kVersion) + " - procedural 3D modeling, rendering and validation\n"
        "\n"
        "Usage:\n"
        "  hypr3d [--root DIR] <command> [options]\n"
        "\n"
        "Human commands:\n"
        "  run <script.hypr> [-o scene.hypr3d]     Run a .hypr script and save the scene\n"
        "  render <input> [-o out.png] [--size 512] [--view iso|front|back|left|right|top|bottom|quad]\n"
        "         [--mode shaded|clay|wire|uv|normals|material_id|section] [--target NAME]\n"
        "         [--bg dark|studio] [--no-smooth] [--perspective] [--transparent]\n"
        "         [--section-axis x|y|z] [--section-pos N]\n"
        "                                          Render a PNG image of a scene or model\n"
        "  view <input> [-o out.html] [--title T] [--size 512]\n"
        "                                          Create a self-contained interactive 3D HTML viewer\n"
        "  export <input> <out> [--format glb|gltf|obj|stl|stl_ascii|native]\n"
        "         [--target NAME] [--units mm|cm|m|in|ft] [--triangulate] [--z-up] [--no-instance]\n"
        "                                          Export a scene or model\n"
        "  inspect <input> [--json]                Print scene/model summary (stats, materials, checks)\n"
        "  check <input> [--json]                  Run validation checks; exits 1 on errors\n"
        "  spec [topic]                            Show the Hypr3D specification text\n"
        "  version                                 Print version\n"
        "  help [command]                          Show help (also: --help, -h)\n"
        "\n"
        "Agent / automation interface (JSON):\n"
        "  tools                                   Print tool definitions as JSON\n"
        "  mcp                                     Start MCP server over stdio\n"
        "  <tool> '<json>'                         Call create/read/update/delete/run/render/export/spec\n"
        "                                          with JSON arguments; prints one JSON envelope\n"
        "\n"
        "Input files: .hypr script, .hypr3d native scene, .obj, or .stl (scripts work everywhere\n"
        "an input is accepted).\n"
        "\n"
        "Global options:\n"
        "  --root DIR    Restrict all file access to DIR (default: current directory)\n"
        "\n"
        "Examples:\n"
        "  hypr3d run examples/demo.hypr -o demo.hypr3d\n"
        "  hypr3d view demo.hypr3d -o demo.html      # open demo.html in a browser\n"
        "  hypr3d render demo.hypr3d -o demo.png --view iso --size 768\n";
}

std::string commandHelp(const std::string& command) {
    if (command == "run") {
        return
            "Usage: hypr3d run <script.hypr|-> [-o scene.hypr3d]\n"
            "\n"
            "Execute a .hypr script. Use '-' to read the script from stdin.\n"
            "Writes the resulting scene as native .hypr3d (default: <script>.hypr3d).\n";
    }
    if (command == "render") {
        return
            "Usage: hypr3d render <input> [-o out.png] [options]\n"
            "\n"
            "Render a scene or model to a PNG image (default output: <input>.png).\n"
            "  --size N                 Image size in pixels, 16..4096 (default 512)\n"
            "  --view NAME              iso, front, back, left, right, top, bottom, quad\n"
            "  --mode NAME              shaded, clay, wire, uv, normals, material_id, section\n"
            "  --bg NAME                dark, studio (bright studio lighting + soft ground shadow)\n"
            "  --no-smooth              Flat normal shading instead of interpolated smooth normals\n"
            "  --target NAME            Render a single object\n"
            "  --perspective            Use a perspective camera\n"
            "  --transparent            Transparent background\n"
            "  --section-axis x|y|z     Section axis for section mode\n"
            "  --section-pos N          Section plane position\n";
    }
    if (command == "view") {
        return
            "Usage: hypr3d view <input> [-o out.html] [--title TEXT] [--size N]\n"
            "\n"
            "Write a self-contained interactive WebGL HTML viewer (default: <input>.html).\n"
            "Open the file in any browser: drag to rotate, shift-drag/right-drag to pan,\n"
            "scroll to zoom, double-click to reset. No network connection is required.\n";
    }
    if (command == "export") {
        return
            "Usage: hypr3d export <input> <out> [options]\n"
            "\n"
            "Export a scene or model. Format defaults to the output file extension.\n"
            "  --format NAME            glb, gltf, obj, stl, stl_ascii, native\n"
            "  --target NAME            Export a single object\n"
            "  --units mm|cm|m|in|ft    Unit conversion\n"
            "  --triangulate            Triangulate faces\n"
            "  --z-up                   Keep Z-up geometry in glTF/GLB (default converts to Y-up)\n"
            "  --no-instance            Do not share identical meshes in glTF/GLB\n";
    }
    if (command == "inspect") {
        return
            "Usage: hypr3d inspect <input> [--json]\n"
            "\n"
            "Print unit, stats, materials, objects and validation findings for a scene.\n"
            "With --json, prints the JSON agent response.\n";
    }
    if (command == "check") {
        return
            "Usage: hypr3d check <input> [--json]\n"
            "\n"
            "Run validation checks and print findings. Exits 1 when errors are found.\n";
    }
    if (command == "spec") {
        return
            "Usage: hypr3d spec [topic|--list]\n"
            "\n"
            "Show the specification text for a topic. Without a topic, lists topics.\n";
    }
    if (command == "tools" || command == "mcp") {
        return generalHelp();
    }
    if (command == "help" || command == "version") {
        return generalHelp();
    }
    return generalHelp();
}

struct ParsedOptions {
    std::map<std::string, std::string> values;
    std::set<std::string> flags;
    std::vector<std::string> positionals;
};

bool parseOptions(const std::vector<std::string>& args,
                  const std::set<std::string>& valueOpts,
                  const std::set<std::string>& flagOpts,
                  ParsedOptions& out,
                  std::string& error) {
    error.clear();
    out = ParsedOptions{};
    bool positionalOnly = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& token = args[i];
        if (positionalOnly) {
            out.positionals.push_back(token);
            continue;
        }
        if (token == "--") {
            positionalOnly = true;
            continue;
        }
        if (token.size() > 1 && token[0] == '-' && token != "-") {
            const std::size_t eq = token.find('=');
            const std::string key = eq == std::string::npos ? token : token.substr(0, eq);
            const bool hasInline = eq != std::string::npos;
            if (flagOpts.count(key) != 0) {
                if (hasInline) {
                    error = "option '" + key + "' does not take a value";
                    return false;
                }
                out.flags.insert(key);
                continue;
            }
            if (valueOpts.count(key) != 0) {
                std::string value;
                if (hasInline) {
                    value = token.substr(eq + 1);
                } else {
                    if (i + 1 >= args.size()) {
                        error = "option '" + key + "' requires a value";
                        return false;
                    }
                    value = args[++i];
                }
                out.values[key] = value;
                continue;
            }
            error = "unknown option '" + key + "'";
            return false;
        }
        out.positionals.push_back(token);
    }
    return true;
}

const std::string* optionValue(const ParsedOptions& opts, const std::string& key) {
    const auto it = opts.values.find(key);
    if (it == opts.values.end()) return nullptr;
    return &it->second;
}

bool parseInteger(const std::string& text, int minValue, int maxValue, int& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != '\0') return false;
    if (value < minValue || value > maxValue) return false;
    out = static_cast<int>(value);
    return true;
}

bool parseDouble(const std::string& text, double& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0') return false;
    out = value;
    return true;
}

std::string lowerExtension(const std::string& path) {
    std::filesystem::path p(path);
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

bool isScriptInput(const std::string& path) {
    const std::string ext = lowerExtension(path);
    return ext == ".hypr" || ext == ".hyprpipe";
}

std::string defaultOutputPath(const std::string& input, const std::string& extension) {
    if (input == "-" || input.empty()) return std::string("scene") + extension;
    std::filesystem::path p(input);
    std::string name = p.filename().string();
    const std::size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot != 0) name = name.substr(0, dot);
    if (name.empty()) name = "scene";
    const std::filesystem::path parent = p.parent_path();
    if (parent.empty()) return name + extension;
    return (parent / (name + extension)).string();
}

std::string readStdin() {
    return std::string(std::istreambuf_iterator<char>(std::cin),
                       std::istreambuf_iterator<char>());
}

std::string formatToolError(const Value& error) {
    std::string message = "unknown error";
    if (const Value* m = error.find("message"); m && m->isString()) message = m->asString();
    std::string out = message;
    if (const Value* code = error.find("code"); code && code->isString()) {
        out = code->asString() + ": " + message;
    }
    if (const Value* line = error.find("line"); line && line->isNumber()) {
        out += " (line " + std::to_string(static_cast<long long>(line->asNumber()));
        if (const Value* col = error.find("column"); col && col->isNumber()) {
            out += ", column " + std::to_string(static_cast<long long>(col->asNumber()));
        }
        out += ")";
    }
    if (const Value* hint = error.find("hint"); hint && hint->isString() && !hint->asString().empty()) {
        out += "\nHint: " + hint->asString();
    }
    if (const Value* suggestion = error.find("suggestion");
        suggestion && suggestion->isString() && !suggestion->asString().empty()) {
        out += "\nDid you mean '" + suggestion->asString() + "'?";
    }
    return out;
}

bool callTool(hypr3d::Session& session,
              const std::string& tool,
              const Value& args,
              Value& result,
              std::string& error) {
    const Value envelope = session.call(tool, args);
    if (const Value* ok = envelope.find("ok"); ok && ok->isBool() && ok->asBool()) {
        const Value* resultValue = envelope.find("result");
        result = resultValue ? *resultValue : Value::object();
        return true;
    }
    const Value* err = envelope.find("error");
    error = err ? formatToolError(*err) : "unknown tool error";
    return false;
}

bool resolveInputPath(const std::string& root,
                      const std::string& input,
                      std::string& resolved,
                      std::string& error) {
    return hypr3d::resolveConfinedPath(root, input, resolved, error);
}

bool loadInputDocument(hypr3d::Session& session,
                       const std::string& input,
                       std::string& error) {
    if (input.empty()) {
        error = "missing input file";
        return false;
    }
    if (isScriptInput(input)) {
        Value result;
        Value args = Value::object();
        args.set("file", Value::string(input));
        return callTool(session, "run", args, result, error);
    }
    std::string resolved;
    if (!resolveInputPath(session.root(), input, resolved, error)) return false;
    return hypr3d::IO::load(resolved, session.document(), error);
}


int commandRun(const std::string& root, const std::vector<std::string>& args) {
    ParsedOptions opts;
    std::string error;
    if (!parseOptions(args, {"-o", "--out", "--scene"}, {}, opts, error)) {
        std::cerr << "error: " << error << "\n";
        return 2;
    }
    if (opts.positionals.size() != 1) {
        std::cerr << "error: run expects exactly one script file\n"
                  << commandHelp("run");
        return 2;
    }
    const std::string input = opts.positionals[0];
    hypr3d::Session session(root);
    Value result;
    if (input == "-") {
        Value runArgs = Value::object();
        runArgs.set("script", Value::string(readStdin()));
        if (!callTool(session, "run", runArgs, result, error)) {
            std::cerr << "error: " << error << "\n";
            return 1;
        }
    } else {
        Value runArgs = Value::object();
        runArgs.set("file", Value::string(input));
        if (!callTool(session, "run", runArgs, result, error)) {
            std::cerr << "error: " << error << "\n";
            return 1;
        }
    }
    const std::string outDisplay = optionValue(opts, "-o")
                                       ? *optionValue(opts, "-o")
                                       : optionValue(opts, "--out")
                                             ? *optionValue(opts, "--out")
                                             : optionValue(opts, "--scene")
                                                   ? *optionValue(opts, "--scene")
                                                   : defaultOutputPath(input, ".hypr3d");
    std::string outResolved;
    if (!resolveInputPath(session.root(), outDisplay, outResolved, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    hypr3d::IO::Result saved;
    hypr3d::IO::Options ioOpts;
    if (!hypr3d::IO::save(session.document(), outResolved, "native", ioOpts, saved)) {
        std::cerr << "error: " << (saved.error.empty() ? "failed to save scene" : saved.error) << "\n";
        return 1;
    }
    const Value stats = hypr3d::documentStats(session.document());
    const auto statNumber = [&](const char* key) -> long long {
        const Value* v = stats.find(key);
        return v && v->isNumber() ? static_cast<long long>(v->asNumber()) : 0;
    };
    std::cout << "Ran " << (input == "-" ? "<stdin>" : input) << " -> wrote " << outDisplay
              << " (" << statNumber("objects") << " objects, " << statNumber("triangles")
              << " triangles, " << statNumber("vertices") << " vertices)\n";
    return 0;
}

int commandRender(const std::string& root, const std::vector<std::string>& args) {
    ParsedOptions opts;
    std::string error;
    const std::set<std::string> valueOpts = {
        "-o", "--out", "--size", "--view", "--mode", "--bg", "--target",
        "--section-axis", "--section-pos"};
    const std::set<std::string> flagOpts = {"--perspective", "--transparent", "--no-smooth"};
    if (!parseOptions(args, valueOpts, flagOpts, opts, error)) {
        std::cerr << "error: " << error << "\n";
        return 2;
    }
    if (opts.positionals.size() != 1) {
        std::cerr << "error: render expects exactly one input file\n"
                  << commandHelp("render");
        return 2;
    }
    const std::string input = opts.positionals[0];
    hypr3d::Session session(root);
    if (!loadInputDocument(session, input, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    const std::string outDisplay = optionValue(opts, "-o")
                                       ? *optionValue(opts, "-o")
                                       : optionValue(opts, "--out")
                                             ? *optionValue(opts, "--out")
                                             : defaultOutputPath(input, ".png");
    std::string outResolved;
    if (!resolveInputPath(session.root(), outDisplay, outResolved, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    Value renderArgs = Value::object();
    renderArgs.set("path", Value::string(outResolved));
    if (const auto* v = optionValue(opts, "--size")) {
        int size = 0;
        if (!parseInteger(*v, 16, 4096, size)) {
            std::cerr << "error: --size must be an integer between 16 and 4096\n";
            return 2;
        }
        renderArgs.set("size", Value::number(size));
    }
    if (const auto* v = optionValue(opts, "--view")) renderArgs.set("view", Value::string(*v));
    if (const auto* v = optionValue(opts, "--mode")) renderArgs.set("mode", Value::string(*v));
    if (const auto* v = optionValue(opts, "--bg")) renderArgs.set("background", Value::string(*v));
    if (opts.flags.count("--no-smooth") != 0) renderArgs.set("smooth", Value::boolean(false));
    if (const auto* v = optionValue(opts, "--target")) renderArgs.set("target", Value::string(*v));
    if (const auto* v = optionValue(opts, "--section-axis")) {
        renderArgs.set("section_axis", Value::string(*v));
    }
    if (const auto* v = optionValue(opts, "--section-pos")) {
        double pos = 0.0;
        if (!parseDouble(*v, pos)) {
            std::cerr << "error: --section-pos must be a number\n";
            return 2;
        }
        renderArgs.set("section_pos", Value::number(pos));
    }
    if (opts.flags.count("--perspective") != 0) {
        renderArgs.set("perspective", Value::boolean(true));
    }
    if (opts.flags.count("--transparent") != 0) {
        renderArgs.set("transparent", Value::boolean(true));
    }
    Value result;
    if (!callTool(session, "render", renderArgs, result, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    const auto numberField = [&](const char* key) -> long long {
        const Value* v = result.find(key);
        return v && v->isNumber() ? static_cast<long long>(v->asNumber()) : 0;
    };
    const auto stringField = [&](const char* key) -> std::string {
        const Value* v = result.find(key);
        return v && v->isString() ? v->asString() : "";
    };
    std::cout << "Rendered " << outDisplay << " (" << numberField("width") << "x"
              << numberField("height") << ", " << stringField("view") << ", "
              << stringField("mode") << ", " << numberField("bytes") << " bytes)\n";
    return 0;
}

int commandView(const std::string& root, const std::vector<std::string>& args) {
    ParsedOptions opts;
    std::string error;
    if (!parseOptions(args, {"-o", "--out", "--title", "--size"}, {}, opts, error)) {
        std::cerr << "error: " << error << "\n";
        return 2;
    }
    if (opts.positionals.size() != 1) {
        std::cerr << "error: view expects exactly one input file\n"
                  << commandHelp("view");
        return 2;
    }
    int previewSize = 512;
    if (const auto* v = optionValue(opts, "--size")) {
        if (!parseInteger(*v, 16, 4096, previewSize)) {
            std::cerr << "error: --size must be an integer between 16 and 4096\n";
            return 2;
        }
    }
    const std::string input = opts.positionals[0];
    hypr3d::Session session(root);
    if (!loadInputDocument(session, input, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    const std::string outDisplay = optionValue(opts, "-o")
                                       ? *optionValue(opts, "-o")
                                       : optionValue(opts, "--out")
                                             ? *optionValue(opts, "--out")
                                             : defaultOutputPath(input, ".html");
    std::string outResolved;
    if (!resolveInputPath(session.root(), outDisplay, outResolved, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    const std::string title = optionValue(opts, "--title")
                                  ? *optionValue(opts, "--title")
                                  : input;
    const std::string html = hypr3d::Viewer::standaloneHtml(session.document(), title, previewSize);
    if (!hypr3d::atomicWriteFile(outResolved, html, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    std::cout << "Wrote " << outDisplay << " (" << html.size()
              << " bytes) - open it in a browser to inspect the 3D model.\n";
    return 0;
}

int commandExport(const std::string& root, const std::vector<std::string>& args) {
    ParsedOptions opts;
    std::string error;
    if (!parseOptions(args, {"--format", "--target", "--units"}, {"--triangulate", "--z-up", "--no-instance"}, opts, error)) {
        std::cerr << "error: " << error << "\n";
        return 2;
    }
    if (opts.positionals.size() != 2) {
        std::cerr << "error: export expects <input> <output>\n"
                  << commandHelp("export");
        return 2;
    }
    const std::string input = opts.positionals[0];
    const std::string outDisplay = opts.positionals[1];
    hypr3d::Session session(root);
    if (!loadInputDocument(session, input, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    std::string format = optionValue(opts, "--format") ? *optionValue(opts, "--format")
                                                       : hypr3d::IO::formatFromPath(outDisplay);
    if (format == "hypr3d") format = "native";
    if (format.empty()) {
        std::cerr << "error: cannot determine export format; pass --format glb|gltf|obj|stl|stl_ascii|native\n";
        return 2;
    }
    if (format != "glb" && format != "gltf" && format != "obj" && format != "stl" &&
        format != "stl_ascii" && format != "native") {
        std::cerr << "error: unknown export format '" << format
                  << "'; expected glb, gltf, obj, stl, stl_ascii, or native\n";
        return 2;
    }
    std::string outResolved;
    if (!resolveInputPath(session.root(), outDisplay, outResolved, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    Value exportArgs = Value::object();
    exportArgs.set("format", Value::string(format));
    exportArgs.set("path", Value::string(outResolved));
    if (const auto* v = optionValue(opts, "--target")) exportArgs.set("target", Value::string(*v));
    if (const auto* v = optionValue(opts, "--units")) exportArgs.set("units", Value::string(*v));
    if (opts.flags.count("--triangulate") != 0) {
        exportArgs.set("triangulate", Value::boolean(true));
    }
    if (opts.flags.count("--z-up") != 0) exportArgs.set("y_up", Value::boolean(false));
    if (opts.flags.count("--no-instance") != 0) exportArgs.set("instance", Value::boolean(false));
    Value result;
    if (!callTool(session, "export", exportArgs, result, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    const Value* bytes = result.find("bytes");
    std::cout << "Exported " << outDisplay << " (" << format << ", "
              << (bytes && bytes->isNumber() ? static_cast<long long>(bytes->asNumber()) : 0)
              << " bytes)\n";
    return 0;
}

std::string findingLine(const hypr3d::Finding& finding) {
    std::ostringstream line;
    line << "[" << hypr3d::severityName(finding.severity) << "] " << finding.entity
         << " (" << finding.rule << ")";
    if (finding.has_measured) {
        line << ": measured " << finding.measured;
        if (finding.has_threshold) line << ", threshold " << finding.threshold;
    }
    if (!finding.hint.empty()) line << " - " << finding.hint;
    return line.str();
}

int commandInspect(const std::string& root, const std::vector<std::string>& args) {
    ParsedOptions opts;
    std::string error;
    if (!parseOptions(args, {}, {"--json"}, opts, error)) {
        std::cerr << "error: " << error << "\n";
        return 2;
    }
    if (opts.positionals.size() != 1) {
        std::cerr << "error: inspect expects exactly one input file\n"
                  << commandHelp("inspect");
        return 2;
    }
    const std::string input = opts.positionals[0];
    hypr3d::Session session(root);
    if (!loadInputDocument(session, input, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    if (opts.flags.count("--json") != 0) {
        Value readArgs = Value::object();
        readArgs.set("checks", Value::boolean(true));
        const Value envelope = session.call("read", readArgs);
        std::cout << envelope.dump() << "\n";
        const Value* ok = envelope.find("ok");
        return ok && ok->isBool() && ok->asBool() ? 0 : 1;
    }
    const hypr3d::Document& doc = session.document();
    const Value stats = hypr3d::documentStats(doc);
    const auto statNumber = [&](const char* key) -> long long {
        const Value* v = stats.find(key);
        return v && v->isNumber() ? static_cast<long long>(v->asNumber()) : 0;
    };
    std::cout << "File: " << input << "\n";
    std::cout << "Unit: " << doc.unit << " (scale " << doc.unit_scale << ")\n";
    std::cout << "Profile: " << doc.profile << "\n";
    std::cout << "Stats: " << statNumber("objects") << " objects, "
              << statNumber("triangles") << " triangles, "
              << statNumber("vertices") << " vertices\n";
    std::cout << "Materials (" << doc.materials.size() << "):\n";
    for (const auto& [name, material] : doc.materials) {
        (void)name;
        std::cout << "  - " << material.name << "  "
                  << hypr3d::MeshKernel::formatColorHex(material.base_color)
                  << "  metallic=" << material.metallic
                  << " roughness=" << material.roughness
                  << " alpha=" << material.alpha << "\n";
    }
    std::cout << "Objects (" << doc.objects.size() << "):\n";
    for (const auto& [name, object] : doc.objects) {
        (void)name;
        const Value summary = hypr3d::objectSummary(object);
        const auto field = [&](const char* key) -> long long {
            const Value* v = summary.find(key);
            return v && v->isNumber() ? static_cast<long long>(v->asNumber()) : 0;
        };
        std::cout << "  - " << object.name << ": " << field("faces") << " faces, "
                  << field("triangles") << " triangles, " << field("vertices")
                  << " vertices, " << field("modifiers") << " modifiers";
        if (!object.visible) std::cout << " (hidden)";
        std::cout << "\n";
    }
    const auto findings = hypr3d::validateDocument(doc, doc.profile, doc.overrides);
    if (findings.empty()) {
        std::cout << "Checks: OK (no findings)\n";
    } else {
        std::cout << "Checks (" << findings.size() << " findings):\n";
        for (const auto& finding : findings) std::cout << "  " << findingLine(finding) << "\n";
    }
    return 0;
}

int commandCheck(const std::string& root, const std::vector<std::string>& args) {
    ParsedOptions opts;
    std::string error;
    if (!parseOptions(args, {}, {"--json"}, opts, error)) {
        std::cerr << "error: " << error << "\n";
        return 2;
    }
    if (opts.positionals.size() != 1) {
        std::cerr << "error: check expects exactly one input file\n"
                  << commandHelp("check");
        return 2;
    }
    const std::string input = opts.positionals[0];
    hypr3d::Session session(root);
    if (!loadInputDocument(session, input, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    const hypr3d::Document& doc = session.document();
    const auto findings = hypr3d::validateDocument(doc, doc.profile, doc.overrides);
    int errors = 0;
    int warnings = 0;
    for (const auto& finding : findings) {
        if (finding.severity == hypr3d::Severity::Error) ++errors;
        else if (finding.severity == hypr3d::Severity::Warning) ++warnings;
    }
    if (opts.flags.count("--json") != 0) {
        Value out = Value::object();
        out.set("ok", Value::boolean(errors == 0));
        Value result = Value::object();
        result.set("profile", Value::string(doc.profile));
        result.set("findings", hypr3d::findingsToJson(findings));
        result.set("state_hash", Value::string(doc.stateHash()));
        result.set("errors", Value::number(errors));
        result.set("warnings", Value::number(warnings));
        out.set("result", result);
        std::cout << out.dump() << "\n";
        return errors == 0 ? 0 : 1;
    }
    if (findings.empty()) {
        std::cout << "OK: no validation issues.\n";
        return 0;
    }
    for (const auto& finding : findings) std::cout << findingLine(finding) << "\n";
    std::cout << (errors == 0 ? "OK" : "FAILED") << ": " << errors << " error(s), "
              << warnings << " warning(s).\n";
    return errors == 0 ? 0 : 1;
}

int commandSpec(const std::string& root, const std::vector<std::string>& args) {
    hypr3d::Session session(root);
    if (args.empty() || args[0] == "--list" || args[0] == "list") {
        Value specArgs = Value::object();
        specArgs.set("list", Value::boolean(true));
        Value result;
        std::string error;
        if (!callTool(session, "spec", specArgs, result, error)) {
            std::cerr << "error: " << error << "\n";
            return 1;
        }
        const Value* topics = result.find("topics");
        std::cout << "Available spec topics:\n";
        if (topics && topics->isArray()) {
            for (const auto& topic : topics->asArray()) {
                if (topic.isString()) std::cout << "  " << topic.asString() << "\n";
            }
        }
        std::cout << "Run 'hypr3d spec <topic>' for details.\n";
        return 0;
    }
    if (args[0].size() > 0 && args[0][0] == '{') {
        std::cerr << "error: JSON spec arguments are for the legacy agent interface; use 'hypr3d spec <topic>'\n";
        return 2;
    }
    Value specArgs = Value::object();
    specArgs.set("topic", Value::string(args[0]));
    Value result;
    std::string error;
    if (!callTool(session, "spec", specArgs, result, error)) {
        std::cerr << "error: " << error << "\n";
        return 1;
    }
    const Value* content = result.find("content");
    if (content && content->isString()) {
        std::cout << content->asString();
        if (content->asString().empty() || content->asString().back() != '\n') std::cout << "\n";
    }
    return 0;
}

bool isLegacyTool(const std::string& command) {
    return command == "create" || command == "read" || command == "update" ||
           command == "delete" || command == "run" || command == "render" ||
           command == "export" || command == "spec";
}

bool looksLikeJsonArguments(const std::vector<std::string>& args) {
    if (args.size() != 1) return false;
    const std::string& text = args[0];
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    return first != std::string::npos && text[first] == '{';
}

int runLegacyTool(const std::string& root, const std::string& command,
                  const std::vector<std::string>& options) {
    std::string argText = "{}";
    if (!options.empty()) argText = options[0];
    Value args;
    std::string parseError;
    if (!hypr3d::Json::tryParse(argText, args, parseError)) {
        std::cout << cliError("INVALID_REQUEST", "invalid JSON arguments: " + parseError).dump() << "\n";
        return 2;
    }
    if (!args.isObject()) {
        std::cout << cliError("INVALID_REQUEST", "tool arguments must be a JSON object").dump() << "\n";
        return 2;
    }
    hypr3d::Session session(root);
    const Value envelope = session.call(command, args);
    std::cout << envelope.dump() << "\n";
    const Value* ok = envelope.find("ok");
    return ok && ok->isBool() && ok->asBool() ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    std::string root;
    std::vector<std::string> rest;
    bool helpRequested = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--root") {
            if (i + 1 >= argc) {
                std::cerr << "error: --root requires a directory\n";
                return 2;
            }
            root = argv[++i];
        } else if (arg.rfind("--root=", 0) == 0) {
            root = arg.substr(7);
        } else if (arg == "--help" || arg == "-h") {
            helpRequested = true;
        } else {
            rest.push_back(arg);
        }
    }
    if (root.empty()) {
        std::error_code ec;
        root = std::filesystem::current_path(ec).string();
        if (ec) {
            std::cerr << "error: cannot determine current directory: " << ec.message() << "\n";
            return 2;
        }
    }
    if (rest.empty()) {
        if (helpRequested) {
            std::cout << generalHelp();
            return 0;
        }
        std::cerr << "hypr3d: missing command\n\n" << generalHelp();
        return 2;
    }
    const std::string command = rest[0];
    const std::vector<std::string> commandArgs(rest.begin() + 1, rest.end());
    if (helpRequested) {
        std::cout << commandHelp(command);
        return 0;
    }
    if (command == "help") {
        if (!commandArgs.empty() && commandArgs[0] != "--all") {
            std::cout << commandHelp(commandArgs[0]);
        } else {
            std::cout << generalHelp();
        }
        return 0;
    }
    if (command == "version" || command == "--version") {
        std::cout << "hypr3d " << kVersion << "\n";
        return 0;
    }
    if (command == "mcp") return hypr3d::runMcpServer(root);
    if (command == "tools") {
        Value out = Value::object();
        out.set("tools", hypr3d::toolDefinitions());
        out.set("schema_bytes", Value::number(static_cast<double>(hypr3d::toolSchemaBytes())));
        std::cout << out.dump() << "\n";
        return 0;
    }

    // Compatibility: legacy agent CLI tool calls pass one JSON object argument.
    // Human commands taking a file path or plain arguments use the readable CLI.
    if (isLegacyTool(command) && (looksLikeJsonArguments(commandArgs) ||
                                  (command == "spec" && commandArgs.size() == 1 &&
                                   !commandArgs[0].empty() && commandArgs[0][0] == '{'))) {
        return runLegacyTool(root, command, commandArgs);
    }

    if (command == "run") return commandRun(root, commandArgs);
    if (command == "render") return commandRender(root, commandArgs);
    if (command == "view") return commandView(root, commandArgs);
    if (command == "export") return commandExport(root, commandArgs);
    if (command == "inspect") return commandInspect(root, commandArgs);
    if (command == "check") return commandCheck(root, commandArgs);
    if (command == "spec") return commandSpec(root, commandArgs);

    std::cerr << "error: unknown command '" << command << "'\n\n" << generalHelp();
    return 2;
}
