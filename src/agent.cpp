#include "hypr3d/agent.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "hypr3d/hypr3d.hpp"
#include "hypr3d/io.hpp"
#include "hypr3d/render.hpp"
#include "hypr3d/util.hpp"
#include "hypr3d/validate.hpp"

namespace hypr3d {

namespace {

Json::Value schemaObject(const std::vector<std::pair<std::string, Json::Value>>& props,
                         const std::vector<std::string>& required = {}) {
    Json::Value obj = Json::Value::object();
    obj.set("type", Json::Value::string("object"));
    Json::Value p = Json::Value::object();
    for (const auto& [name, value] : props) p.set(name, value);
    obj.set("properties", p);
    if (!required.empty()) {
        Json::Value req = Json::Value::array();
        for (const std::string& name : required) req.push(Json::Value::string(name));
        obj.set("required", req);
    }
    obj.set("additionalProperties", Json::Value::boolean(false));
    return obj;
}

Json::Value schemaType(const std::string& type) {
    Json::Value v = Json::Value::object();
    v.set("type", Json::Value::string(type));
    return v;
}

Json::Value schemaEnum(const std::vector<std::string>& values) {
    Json::Value v = Json::Value::object();
    v.set("type", Json::Value::string("string"));
    Json::Value arr = Json::Value::array();
    for (const std::string& s : values) arr.push(Json::Value::string(s));
    v.set("enum", arr);
    return v;
}

std::string stringField(const Json::Value& obj, const std::string& key) {
    const Json::Value* v = obj.find(key);
    return (v && v->isString()) ? v->asString() : "";
}

bool rejectUnknown(const Json::Value& obj, const std::vector<std::string>& allowed,
                   const std::string& tool, Json::Value& error) {
    if (!obj.isObject()) {
        error = Json::Value::object();
        Json::Value e = Json::Value::object();
        e.set("code", Json::Value::string("INVALID_REQUEST"));
        e.set("message", Json::Value::string("arguments for '" + tool + "' must be an object"));
        error.set("ok", Json::Value::boolean(false));
        error.set("error", e);
        return false;
    }
    for (const auto& [key, value] : obj.asObject()) {
        (void)value;
        if (std::find(allowed.begin(), allowed.end(), key) == allowed.end()) {
            error = Json::Value::object();
            Json::Value e = Json::Value::object();
            e.set("code", Json::Value::string("INVALID_REQUEST"));
            e.set("message", Json::Value::string("unknown argument '" + key + "' for tool '" + tool + "'"));
            e.set("field", Json::Value::string(key));
            error.set("ok", Json::Value::boolean(false));
            error.set("error", e);
            return false;
        }
    }
    return true;
}

bool requireStringField(const Json::Value& obj, const std::string& key, std::string& out,
                        Json::Value& error) {
    const Json::Value* v = obj.find(key);
    if (!v || !v->isString()) {
        error = Json::Value::object();
        Json::Value e = Json::Value::object();
        e.set("code", Json::Value::string("INVALID_REQUEST"));
        e.set("message", Json::Value::string("missing or invalid string argument '" + key + "'"));
        e.set("field", Json::Value::string(key));
        error.set("ok", Json::Value::boolean(false));
        error.set("error", e);
        return false;
    }
    out = v->asString();
    return true;
}

std::string jsonToLangLiteral(const Json::Value& v, bool& ok) {
    ok = true;
    if (v.isBool()) return v.asBool() ? "true" : "false";
    if (v.isNumber()) {
        std::ostringstream out;
        out.precision(15);
        out << v.asNumber();
        return out.str();
    }
    if (v.isString()) {
        std::ostringstream out;
        out << '"';
        for (char c : v.asString()) {
            switch (c) {
                case '\\': out << "\\\\"; break;
                case '"': out << "\\\""; break;
                case '\n': out << "\\n"; break;
                case '\r': out << "\\r"; break;
                case '\t': out << "\\t"; break;
                default: out << c; break;
            }
        }
        out << '"';
        return out.str();
    }
    if (v.isArray()) {
        std::ostringstream out;
        out << "[";
        bool first = true;
        for (const auto& item : v.asArray()) {
            if (!first) out << ", ";
            first = false;
            bool itemOk = true;
            out << jsonToLangLiteral(item, itemOk);
            if (!itemOk) { ok = false; return ""; }
        }
        out << "]";
        return out.str();
    }
    ok = false;
    return "";
}

Json::Value invalidError(const std::string& message) {
    Json::Value e = Json::Value::object();
    e.set("code", Json::Value::string("INVALID_REQUEST"));
    e.set("message", Json::Value::string(message));
    return e;
}

Json::Value envelopeError(const Json::Value& error) {
    Json::Value out = Json::Value::object();
    out.set("ok", Json::Value::boolean(false));
    out.set("error", error);
    return out;
}

bool parseVec3(const Json::Value& v, Vec3& out) {
    if (!v.isArray() || v.asArray().size() != 3) return false;
    for (int i = 0; i < 3; ++i) {
        if (!v.asArray()[static_cast<std::size_t>(i)].isNumber()) return false;
    }
    out.x = v.asArray()[0].asNumber();
    out.y = v.asArray()[1].asNumber();
    out.z = v.asArray()[2].asNumber();
    return true;
}

std::string stripCollectionPrefix(const std::string& target) {
    const std::size_t slash = target.find('/');
    if (slash == std::string::npos) return target;
    return target.substr(slash + 1);
}

bool parseMaterialColor(const Json::Value& v, Vec3& color) {
    if (v.isString()) {
        bool ok = false;
        color = MeshKernel::parseColorHex(v.asString(), &ok);
        return ok;
    }
    if (v.isNumber()) {
        const double val = v.asNumber();
        color = {val, val, val};
        return true;
    }
    if (v.isArray() && v.asArray().size() == 3) {
        for (int i = 0; i < 3; ++i) {
            if (!v.asArray()[static_cast<std::size_t>(i)].isNumber()) return false;
        }
        color = {v.asArray()[0].asNumber(), v.asArray()[1].asNumber(), v.asArray()[2].asNumber()};
        return true;
    }
    return false;
}

std::string escapeScriptString(const std::string& s) {
    std::ostringstream out;
    out << '"';
    for (char c : s) {
        if (c == '\\' || c == '"') out << '\\';
        if (c == '\n') { out << "\\n"; continue; }
        out << c;
    }
    out << '"';
    return out.str();
}

Json::Value diffChanged(const Document& before, const Document& after) {
    Json::Value changed = Json::Value::array();
    std::set<std::string> names;
    for (const auto& [n, o] : before.objects) { (void)o; names.insert(n); }
    for (const auto& [n, o] : after.objects) { (void)o; names.insert(n); }
    const Json::Value beforeJson = before.toJson();
    const Json::Value afterJson = after.toJson();
    const Json::Value& bo = beforeJson.at("objects");
    const Json::Value& ao = afterJson.at("objects");
    const Json::Value& bm = beforeJson.at("materials");
    const Json::Value& am = afterJson.at("materials");
    for (const std::string& n : names) {
        const Json::Value* b = bo.find(n);
        const Json::Value* a = ao.find(n);
        if (!a || !b || b->dump() != a->dump()) changed.push(Json::Value::string(n));
    }
    std::set<std::string> mats;
    for (const auto& [n, m] : before.materials) { (void)m; mats.insert(n); }
    for (const auto& [n, m] : after.materials) { (void)m; mats.insert(n); }
    for (const std::string& n : mats) {
        const Json::Value* b = bm.find(n);
        const Json::Value* a = am.find(n);
        if (!a || !b || b->dump() != a->dump()) changed.push(Json::Value::string(n));
    }
    if (changed.size() == 0 && before.stateHash() != after.stateHash()) {
        changed.push(Json::Value::string("document"));
    }
    return changed;
}

const std::vector<std::string>& specTopics() {
    static const std::vector<std::string> topics = {
        "language", "selectors", "modifiers", "materials", "uv", "game",
        "render", "io", "limits", "stdlib", "grammar", "skill"};
    return topics;
}

const std::map<std::string, std::string>& specTexts() {
    static const std::map<std::string, std::string> texts = {
        {"language",
         "Hypr-Pipe: statements separated by newlines; # comments; numbers, strings, booleans, lists; variables and assignments; def macros; | pipe; positional and keyword arguments; if/else expressions; list comprehensions; range(); nested calls. Top-level bindings persist across run calls; names beginning with _ are call-local."},
        {"selectors",
         "Faces/edges/vertices are selected with select([target], [indices], faces=[...], normal=..., material=..., area_min=..., position=[min,max], boundary=true, sharp=..., connected=..., mode=...). Combine selections with &, | and -. save(\"name\") and recall by string or save_selection/current_selection persist across calls. Edits target the current selection."},
        {"modifiers",
         "The non-destructive modifier stack is edited with mod(\"type\", ...) or add_modifier(...), remove_modifier(name), update_modifier(name, ...), reorder_modifier(name, index), toggle_modifier(name, enabled), apply_modifiers(), and modifiers()/list_modifiers(). Supported types: bevel, mirror, array, radial, solidify, subsurf, boolean, decimate, triangulate. Base meshes remain unchanged until apply_modifiers."},
        {"materials",
         "Create named Principled materials with material(\"name\", color=\"#rrggbb\", metallic=0.0, roughness=0.5, emissive=\"#000000\", alpha=1.0) or mat(...). Assign with assign_material(\"name\", selection=...) or material(\"name\"). Materials use base colour, metallic, roughness, emissive and alpha; multiple slots and per-face assignment are supported."},
        {"uv",
         "UV operations: uv_project(axis, scale=1.0, offset=[0,0]) / planarProjectUV, boxProjectUV(scale, offset), uv_scale([u,v]), uv_flip(axis), and seam marking. UV metrics report texel density and out-of-range faces; every face needs UVs for validation."},
        {"game",
         "Game ops: lod(\"base\", ratios=[0.5,0.25], preserve_uv=true) creates lod_N objects by monotonic decimation; collision(\"name\", type=\"box\"|\"convex\"|\"mesh\") creates a collision proxy for the current/target object; expect(condition, \"message\") asserts a budget and rolls back on failure; triangulate before export as needed."},
        {"render",
         "render writes an RGBA PNG: views quad, front, back, left, right, top, bottom, iso; modes shaded, clay, wire, uv, normals, material_id, section; size 16..4096 (default 256); background dark|studio (studio adds a bright neutral studio and soft ground shadow); smooth=true|false normal shading; transparent background; orthographic default or perspective; target object framing; section_axis x|y|z and section_pos clip the positive side. CPU backend is always available."},
        {"io",
         "export writes atomically: glb (binary glTF 2.0), gltf (embedded base64 buffer), obj, stl (binary), stl_ascii, native (.hypr3d JSON). glTF/GLB convert Z-up to Y-up by default (y_up=false keeps Z-up) and share identical meshes via instancing (instance=false disables it). Import OBJ and native with create(source=\"path\") or create(path=\"path\"). All paths resolve inside the session root; traversal and absolute paths outside root are rejected."},
        {"limits",
         "Limits per call: at most 10,000 statements, 500,000 faces per object, 10,000 list items, macro recursion depth 32, 10 second evaluation budget and a best-effort 512 MB allocation budget. Violations return LIMIT_EXCEEDED cleanly."},
        {"stdlib",
         "Primitives: box, plane, circle/polygon, cylinder, cone (optional top_radius for frustums), loft, revolve, sweep, sphere, icosphere, torus. Math: sin, cos, tan, atan2, sqrt, pow, abs, min, max, lerp, pi; str/format and list indexing. Directives: profile(\"vehicle\"|\"prop\"|\"building\"|\"kit\"|\"cad\"), cad(watertight=true, strict=true) for closed-solid CAD checks (open/non-manifold edges become errors, UV/material/grounding requirements are relaxed, export is blocked on errors), and intent(\"seated\"). Transforms: move/translate, rot/rotate, scale, mirror, align, on, snap, align_z0. Edits: extrude, inset, bevel, subdivide, triangulate, join, separate, flip, recalc_normals. Material/UV/selection/modifier/game operations are documented in their topics."},
        {"grammar",
         "v0.1 explanatory note: Hypr-Pipe accepts statements of assignments, single-expression def macros and indented multi-line def/for/if blocks, expressions, function calls with positional/keyword arguments, lists, indexing and comprehensions, if/else conditionals, binary arithmetic/comparison/logical operators (including %), selection operators | & -, and pipe chains expr | call(...). A formal GBNF grammar is deferred beyond v0.1."},
        {"skill",
         "Workflow for agents: use create to add a named primitive or material, update to transform/assign materials/edit modifier stacks, run Hypr-Pipe for batch modeling and assertions, read with checks:true to validate, render to PNG for visual inspection, and export to GLB/glTF/OBJ/STL/native. Always name objects, assign materials and UVs, place geometry on z=0, and finish with read(checks:true) before export."}
    };
    return texts;
}

}  // namespace

Json::Value toolDefinitions() {
    const std::vector<std::string> views = {"quad", "front", "back", "left", "right", "top", "bottom", "iso"};
    const std::vector<std::string> modes = {"shaded", "clay", "wire", "uv", "normals", "material_id", "section"};
    const std::vector<std::string> profiles = {"prop", "vehicle", "building", "kit", "cad"};
    const std::vector<std::string> formats = {"glb", "gltf", "obj", "stl", "stl_ascii", "native"};
    const std::vector<std::string> units = {"mm", "cm", "m", "in", "ft"};

    Json::Value tools = Json::Value::array();

    Json::Value createTool = Json::Value::object();
    createTool.set("name", Json::Value::string("create"));
    createTool.set("description", Json::Value::string("Create a primitive, material, object, collision or LOD, or import a source file."));
    createTool.set("inputSchema", schemaObject({
        {"type", schemaEnum({"box", "plane", "circle", "polygon", "cylinder", "cone", "sphere", "icosphere", "torus", "material", "object", "collision", "lod"})},
        {"name", schemaType("string")},
        {"args", schemaType("object")},
        {"source", schemaType("string")},
        {"path", schemaType("string")},
        {"material", schemaType("string")}
    }));
    tools.push(createTool);

    Json::Value readTool = Json::Value::object();
    readTool.set("name", Json::Value::string("read"));
    readTool.set("description", Json::Value::string("Read scene summary, history, or run validation checks."));
    readTool.set("inputSchema", schemaObject({
        {"target", schemaType("string")},
        {"checks", schemaType("boolean")},
        {"profile", schemaEnum(profiles)},
        {"history", schemaType("boolean")}
    }));
    tools.push(readTool);

    Json::Value updateTool = Json::Value::object();
    updateTool.set("name", Json::Value::string("update"));
    updateTool.set("description", Json::Value::string("Atomically update object/material/document properties or apply ops."));
    updateTool.set("inputSchema", schemaObject({
        {"target", schemaType("string")},
        {"props", schemaType("object")},
        {"ops", schemaType("array")}
    }, {"target"}));
    tools.push(updateTool);

    Json::Value deleteTool = Json::Value::object();
    deleteTool.set("name", Json::Value::string("delete"));
    deleteTool.set("description", Json::Value::string("Delete an object or unused material."));
    deleteTool.set("inputSchema", schemaObject({{"target", schemaType("string")}}, {"target"}));
    tools.push(deleteTool);

    Json::Value runTool = Json::Value::object();
    runTool.set("name", Json::Value::string("run"));
    runTool.set("description", Json::Value::string("Evaluate a Hypr-Pipe script/file transactionally, or manage history."));
    runTool.set("inputSchema", schemaObject({
        {"script", schemaType("string")},
        {"file", schemaType("string")},
        {"command", schemaEnum({"undo", "redo", "checkpoint", "rollback", "reset"})},
        {"name", schemaType("string")}
    }));
    tools.push(runTool);

    Json::Value renderTool = Json::Value::object();
    renderTool.set("name", Json::Value::string("render"));
    renderTool.set("description", Json::Value::string("Render a view or diagnostic mode to an RGBA PNG."));
    renderTool.set("inputSchema", schemaObject({
        {"path", schemaType("string")},
        {"target", schemaType("string")},
        {"view", schemaEnum(views)},
        {"mode", schemaEnum(modes)},
        {"background", schemaEnum({"dark", "studio"})},
        {"smooth", schemaType("boolean")},
        {"size", schemaType("integer")},
        {"perspective", schemaType("boolean")},
        {"transparent", schemaType("boolean")},
        {"section_axis", schemaEnum({"x", "y", "z"})},
        {"section_pos", schemaType("number")}
    }, {"path"}));
    tools.push(renderTool);

    Json::Value exportTool = Json::Value::object();
    exportTool.set("name", Json::Value::string("export"));
    exportTool.set("description", Json::Value::string("Export the document to glTF/GLB, OBJ, STL or native JSON."));
    exportTool.set("inputSchema", schemaObject({
        {"format", schemaEnum(formats)},
        {"path", schemaType("string")},
        {"target", schemaType("string")},
        {"triangulate", schemaType("boolean")},
        {"y_up", schemaType("boolean")},
        {"instance", schemaType("boolean")},
        {"units", schemaEnum(units)}
    }, {"format", "path"}));
    tools.push(exportTool);

    Json::Value specTool = Json::Value::object();
    specTool.set("name", Json::Value::string("spec"));
    specTool.set("description", Json::Value::string("Return progressive documentation topics or list them."));
    specTool.set("inputSchema", schemaObject({
        {"topic", schemaType("string")},
        {"list", schemaType("boolean")}
    }));
    tools.push(specTool);
    return tools;
}

std::size_t toolSchemaBytes() {
    return toolDefinitions().dump().size();
}

Session::Session(std::string root) : root_(std::move(root)) {
    history_.push_back(doc_);
}

Json::Value Session::ok(const Json::Value& result) {
    Json::Value out = Json::Value::object();
    out.set("ok", Json::Value::boolean(true));
    out.set("result", result);
    return out;
}

Json::Value Session::fail(const std::string& code, const std::string& message) {
    Json::Value e = Json::Value::object();
    e.set("code", Json::Value::string(code));
    e.set("message", Json::Value::string(message));
    return envelopeError(e);
}

Json::Value Session::errorJson(const std::string& code, const std::string& message,
                               const std::string& field) {
    Json::Value e = Json::Value::object();
    e.set("code", Json::Value::string(code));
    e.set("message", Json::Value::string(message));
    if (!field.empty()) e.set("field", Json::Value::string(field));
    return e;
}

Json::Value Session::fail(const Lang::Error& error) {
    std::string code = error.code;
    if (code == "LEX_ERROR") code = "PARSE_ERROR";
    else if (code == "ALREADY_EXISTS") code = "CONFLICT";
    else if (code == "OPERATION_ERROR" || code == "UNDEFINED_NAME" || code == "UNSUPPORTED") code = "EVAL_ERROR";
    Json::Value e = Json::Value::object();
    e.set("code", Json::Value::string(code));
    e.set("message", Json::Value::string(error.message));
    if (error.hasLine) e.set("line", Json::Value::number(static_cast<double>(error.line)));
    if (error.hasColumn) e.set("column", Json::Value::number(static_cast<double>(error.column)));
    if (!error.expected.empty()) e.set("expected", Json::Value::string(error.expected));
    if (!error.found.empty()) e.set("found", Json::Value::string(error.found));
    if (!error.suggestion.empty()) e.set("suggestion", Json::Value::string(error.suggestion));
    if (!error.topic.empty()) e.set("topic", Json::Value::string(error.topic));
    return envelopeError(e);
}

void Session::pushHistory() {
    if (historyIndex_ + 1 < history_.size()) history_.resize(historyIndex_ + 1);
    history_.push_back(doc_);
    historyIndex_ = history_.size() - 1;
    if (history_.size() > 128) {
        history_.erase(history_.begin());
        historyIndex_ = history_.size() - 1;
    }
}

bool Session::historyCommand(const std::string& command, const std::string& argument,
                             std::string& error) {
    error.clear();
    if (command == "undo") {
        if (historyIndex_ == 0) { error = "nothing to undo"; return false; }
        --historyIndex_;
        doc_ = history_[historyIndex_];
        return true;
    }
    if (command == "redo") {
        if (historyIndex_ + 1 >= history_.size()) { error = "nothing to redo"; return false; }
        ++historyIndex_;
        doc_ = history_[historyIndex_];
        return true;
    }
    if (command == "checkpoint") {
        if (argument.empty()) { error = "checkpoint requires a name"; return false; }
        checkpoints_[argument] = doc_;
        return true;
    }
    if (command == "rollback") {
        auto it = checkpoints_.find(argument);
        if (it == checkpoints_.end()) { error = "checkpoint '" + argument + "' not found"; return false; }
        doc_ = it->second;
        pushHistory();
        return true;
    }
    if (command == "reset") {
        doc_ = Document{};
        pushHistory();
        return true;
    }
    error = "unknown history command '" + command + "'";
    return false;
}

bool Session::applyScript(const std::string& script, Document& doc, Lang::RuntimeState& state,
                          std::vector<std::pair<std::string, std::string>>& pendingHistory,
                          Json::Value& errorOut) {
    state.history = [&pendingHistory](const std::string& command, const std::string& argument,
                                      std::string& error) {
        pendingHistory.emplace_back(command, argument);
        (void)error;
        return true;
    };
    const Lang::EvalOutcome outcome = Lang::evaluate(script, doc, state);
    if (!outcome.ok) {
        errorOut = fail(outcome.error);
        return false;
    }
    return true;
}

std::string Session::resolveObjectName(const Document& doc, const std::string& target) const {
    if (doc.objects.count(target) != 0) return target;
    const std::string stripped = stripCollectionPrefix(target);
    if (doc.objects.count(stripped) != 0) return stripped;
    return "";
}

std::string Session::uniqueName(const Document& doc, const std::string& requested,
                                const std::string& prefix) const {
    if (!requested.empty()) {
        if (doc.objects.count(requested) != 0 || doc.materials.count(requested) != 0) return "";
        return requested;
    }
    for (int i = 1; i < 100000; ++i) {
        const std::string candidate = prefix + "_" + std::to_string(i);
        if (doc.objects.count(candidate) == 0 && doc.materials.count(candidate) == 0) return candidate;
    }
    return prefix;
}

Json::Value Session::call(const std::string& tool, const Json::Value& args) {
    if (tool == "create") return create(args);
    if (tool == "read") return read(args);
    if (tool == "update") return update(args);
    if (tool == "delete") return remove(args);
    if (tool == "run") return run(args);
    if (tool == "render") return render(args);
    if (tool == "export") return exportFile(args);
    if (tool == "spec") return spec(args);
    return fail("INVALID_REQUEST", "unknown tool '" + tool + "'");
}

Json::Value Session::create(const Json::Value& args) {
    Json::Value err;
    if (!rejectUnknown(args, {"type", "name", "args", "source", "path", "material"}, "create", err)) return err;
    const std::string type = stringField(args, "type");
    const std::string requestedName = stringField(args, "name");
    const std::string source = stringField(args, "source");
    const std::string pathArg = stringField(args, "path");
    const std::string materialArg = stringField(args, "material");

    const bool importRequested = !source.empty() || !pathArg.empty();
    if (importRequested) {
        const std::string input = !source.empty() ? source : pathArg;
        std::string resolved;
        std::string ioError;
        if (!resolveConfinedPath(root_, input, resolved, ioError)) return fail("IO_ERROR", ioError);
        Document imported;
        if (!IO::load(resolved, imported, ioError)) return fail("IO_ERROR", ioError);
        Document next = doc_;
        std::vector<std::string> changed;
        for (auto& [matName, mat] : imported.materials) {
            if (next.materials.count(matName) == 0) next.materials[matName] = mat;
        }
        for (auto& [objName, obj] : imported.objects) {
            std::string finalName = objName;
            if (next.objects.count(finalName) != 0) {
                int suffix = 1;
                while (next.objects.count(finalName + "_" + std::to_string(suffix)) != 0) ++suffix;
                finalName = objName + "_" + std::to_string(suffix);
            }
            obj.name = finalName;
            if (next.collections.count(obj.collection) != 0) {
                next.collections[obj.collection].insert(finalName);
            }
            if (!materialArg.empty()) {
                auto mit = next.materials.find(materialArg);
                if (mit == next.materials.end()) return fail("NOT_FOUND", "material '" + materialArg + "' does not exist");
                MeshKernel::Material mat = mit->second;
                mat.name = materialArg;
                int slot = -1;
                for (std::size_t i = 0; i < obj.mesh.materials.size(); ++i) {
                    if (obj.mesh.materials[i].name == materialArg) { slot = static_cast<int>(i); break; }
                }
                if (slot < 0) {
                    obj.mesh.materials.push_back(mat);
                    slot = static_cast<int>(obj.mesh.materials.size() - 1);
                }
                std::vector<int> allFaces;
                for (std::size_t i = 0; i < obj.mesh.faces.size(); ++i) allFaces.push_back(static_cast<int>(i));
                MeshKernel::assignMaterial(obj.mesh, allFaces, slot);
            }
            changed.push_back(finalName);
            next.objects[finalName] = std::move(obj);
        }
        doc_ = std::move(next);
        pushHistory();
        Json::Value result = Json::Value::object();
        Json::Value changedJson = Json::Value::array();
        for (const std::string& n : changed) changedJson.push(Json::Value::string(n));
        result.set("changed", changedJson);
        result.set("stats", documentStats(doc_));
        result.set("warnings", Json::Value::array());
        return ok(result);
    }

    if (type.empty()) return fail("INVALID_REQUEST", "create requires 'type' or 'source'/'path'");
    const Json::Value* argsField = args.find("args");
    Json::Value innerArgs = (argsField && argsField->isObject()) ? *argsField : Json::Value::object();
    if (argsField && !argsField->isObject()) return fail("INVALID_REQUEST", "'args' must be an object");

    if (type == "material") {
        std::string matName = requestedName.empty() ? "material" : requestedName;
        if (doc_.materials.count(matName) != 0 || doc_.objects.count(matName) != 0) {
            const std::string unique = uniqueName(doc_, "", "material");
            if (requestedName.empty()) matName = unique;
            else return fail("CONFLICT", "material '" + matName + "' already exists");
        }
        MeshKernel::Material mat;
        mat.name = matName;
        auto applyColor = [&](const char* key, Vec3& target) -> bool {
            const Json::Value* v = innerArgs.find(key);
            if (!v) return true;
            return parseMaterialColor(*v, target);
        };
        if (!applyColor("color", mat.base_color) || !applyColor("base_color", mat.base_color)) {
            return fail("ARGUMENT_ERROR", "invalid material color");
        }
        if (!applyColor("emissive", mat.emissive)) return fail("ARGUMENT_ERROR", "invalid emissive color");
        if (const Json::Value* v = innerArgs.find("metallic"); v && v->isNumber()) mat.metallic = v->asNumber();
        if (const Json::Value* v = innerArgs.find("roughness"); v && v->isNumber()) mat.roughness = v->asNumber();
        if (const Json::Value* v = innerArgs.find("alpha"); v && v->isNumber()) mat.alpha = v->asNumber();
        doc_.materials[matName] = mat;
        pushHistory();
        Json::Value result = Json::Value::object();
        Json::Value changedJson = Json::Value::array();
        changedJson.push(Json::Value::string(matName));
        result.set("changed", changedJson);
        result.set("stats", documentStats(doc_));
        result.set("warnings", Json::Value::array());
        return ok(result);
    }

    const bool primitive = type == "box" || type == "plane" || type == "circle" ||
                           type == "polygon" || type == "cylinder" || type == "cone" ||
                           type == "sphere" || type == "icosphere" || type == "torus";
    Document next = doc_;
    Lang::RuntimeState nextState = state_;
    std::string script;
    if (primitive) {
        const std::string objName = uniqueName(next, requestedName, type);
        if (objName.empty()) return fail("CONFLICT", "object '" + requestedName + "' already exists");
        script = type + "(";
        script += "name=" + escapeScriptString(objName);
        for (const auto& [key, value] : innerArgs.asObject()) {
            bool litOk = true;
            const std::string lit = jsonToLangLiteral(value, litOk);
            if (!litOk) return fail("INVALID_REQUEST", "args." + key + " must be a JSON scalar or array");
            script += ", " + key + "=" + lit;
        }
        if (!materialArg.empty()) {
            script += ", material=" + escapeScriptString(materialArg);
        }
        script += ")";
    } else if (type == "object") {
        const std::string primitiveKind = stringField(innerArgs, "primitive");
        if (primitiveKind.empty()) {
            const std::string objName = uniqueName(next, requestedName, "object");
            if (objName.empty()) return fail("CONFLICT", "object '" + requestedName + "' already exists");
            SceneObject obj;
            obj.name = objName;
            next.objects[objName] = obj;
            doc_ = std::move(next);
            pushHistory();
            Json::Value result = Json::Value::object();
            Json::Value changedJson = Json::Value::array();
            changedJson.push(Json::Value::string(objName));
            result.set("changed", changedJson);
            result.set("stats", documentStats(doc_));
            result.set("warnings", Json::Value::array());
            return ok(result);
        }
        const std::string objName = uniqueName(next, requestedName, primitiveKind);
        if (objName.empty()) return fail("CONFLICT", "object '" + requestedName + "' already exists");
        script = primitiveKind + "(name=" + escapeScriptString(objName);
        for (const auto& [key, value] : innerArgs.asObject()) {
            if (key == "primitive") continue;
            bool litOk = true;
            const std::string lit = jsonToLangLiteral(value, litOk);
            if (!litOk) return fail("INVALID_REQUEST", "args." + key + " must be a JSON scalar or array");
            script += ", " + key + "=" + lit;
        }
        if (!materialArg.empty()) script += ", material=" + escapeScriptString(materialArg);
        script += ")";
    } else if (type == "collision" || type == "lod") {
        std::string sourceName = stringField(innerArgs, "source");
        if (sourceName.empty()) sourceName = stringField(innerArgs, "target");
        if (sourceName.empty()) {
            if (resolveObjectName(next, requestedName) != "" && next.objects.size() <= 1) sourceName = requestedName;
            else if (!state_.currentObject.empty() && next.objects.count(state_.currentObject) != 0) sourceName = state_.currentObject;
        }
        if (sourceName.empty() && next.objects.size() == 1) sourceName = next.objects.begin()->first;
        sourceName = resolveObjectName(next, sourceName);
        if (sourceName.empty()) return fail("NOT_FOUND", "no source object available for " + type);
        nextState.currentObject = sourceName;
        if (type == "collision") {
            std::string collisionName = requestedName;
            if (collisionName.empty()) collisionName = stringField(innerArgs, "name");
            if (collisionName.empty()) collisionName = sourceName + "_collision";
            if (next.objects.count(collisionName) != 0) return fail("CONFLICT", "object '" + collisionName + "' already exists");
            std::string colType = stringField(innerArgs, "type");
            if (colType.empty()) colType = "box";
            if (colType == "trimesh") colType = "mesh";
            script = "collision(" + escapeScriptString(collisionName) + ", type=" + escapeScriptString(colType) + ")";
        } else {
            std::string base = requestedName.empty() ? stringField(innerArgs, "name") : requestedName;
            if (base.empty()) base = sourceName + "_lod";
            script = "lod(" + escapeScriptString(base);
            if (const Json::Value* ratios = innerArgs.find("ratios"); ratios) {
                bool litOk = true;
                script += ", ratios=" + jsonToLangLiteral(*ratios, litOk);
                if (!litOk) return fail("ARGUMENT_ERROR", "args.ratios must be a list of numbers");
            } else if (const Json::Value* ratio = innerArgs.find("ratio"); ratio) {
                bool litOk = true;
                script += ", ratio=" + jsonToLangLiteral(*ratio, litOk);
                if (!litOk) return fail("ARGUMENT_ERROR", "args.ratio must be a number");
            } else if (const Json::Value* levels = innerArgs.find("levels"); levels) {
                bool litOk = true;
                script += ", levels=" + jsonToLangLiteral(*levels, litOk);
                if (!litOk) return fail("ARGUMENT_ERROR", "args.levels must be a number");
            } else {
                script += ", ratios=[0.5, 0.25]";
            }
            if (const Json::Value* preserve = innerArgs.find("preserve_uv"); preserve && preserve->isBool()) {
                script += std::string(", preserve_uv=") + (preserve->asBool() ? "true" : "false");
            }
            script += ")";
        }
    } else {
        return fail("INVALID_REQUEST", "unknown create type '" + type + "'");
    }

    std::vector<std::pair<std::string, std::string>> pending;
    Json::Value scriptError;
    if (!applyScript(script, next, nextState, pending, scriptError)) return scriptError;
    for (const auto& [cmd, arg] : pending) {
        std::string histErr;
        std::string hcmd = cmd;
        std::string harg = arg;
        // Execute queued history commands against a temporary state by applying them now.
        if (hcmd == "undo") {
            if (historyIndex_ == 0) return fail("EVAL_ERROR", "nothing to undo");
            --historyIndex_;
            next = history_[historyIndex_];
        } else if (hcmd == "redo") {
            if (historyIndex_ + 1 >= history_.size()) return fail("EVAL_ERROR", "nothing to redo");
            ++historyIndex_;
            next = history_[historyIndex_];
        } else if (hcmd == "checkpoint") {
            checkpoints_[harg] = next;
        } else if (hcmd == "rollback") {
            auto it = checkpoints_.find(harg);
            if (it == checkpoints_.end()) return fail("NOT_FOUND", "checkpoint '" + harg + "' not found");
            next = it->second;
        } else if (hcmd == "reset") {
            next = Document{};
        }
        (void)histErr;
    }
    Json::Value changed = diffChanged(doc_, next);
    doc_ = std::move(next);
    state_ = std::move(nextState);
    pushHistory();
    Json::Value result = Json::Value::object();
    result.set("changed", changed);
    result.set("stats", documentStats(doc_));
    result.set("warnings", Json::Value::array());
    return ok(result);
}

Json::Value Session::read(const Json::Value& args) {
    Json::Value err;
    if (!rejectUnknown(args, {"target", "checks", "profile", "history"}, "read", err)) return err;
    for (const char* key : {"checks", "history"}) {
        if (const Json::Value* v = args.find(key); v && !v->isBool()) {
            return fail("INVALID_REQUEST", std::string("'") + key + "' must be a boolean");
        }
    }
    std::string profile = doc_.profile;
    if (const Json::Value* p = args.find("profile"); p && p->isString()) {
        profile = p->asString();
        if (profile != "prop" && profile != "vehicle" && profile != "building" &&
            profile != "kit" && profile != "cad") {
            return fail("INVALID_REQUEST", "unknown profile '" + profile + "'");
        }
    } else if (p) {
        return fail("INVALID_REQUEST", "'profile' must be a string");
    }
    std::string target;
    if (const Json::Value* t = args.find("target"); t) {
        if (!t->isString()) return fail("INVALID_REQUEST", "'target' must be a string");
        target = t->asString();
    }
    const bool checks = args.find("checks") && args.find("checks")->asBool();
    Json::Value result = Json::Value::object();
    if (checks) {
        result.set("profile", Json::Value::string(profile));
        result.set("findings", findingsToJson(validateDocument(doc_, profile, doc_.overrides)));
        result.set("state_hash", Json::Value::string(doc_.stateHash()));
        result.set("stats", documentStats(doc_));
        return ok(result);
    }
    result.set("state_hash", Json::Value::string(doc_.stateHash()));
    result.set("stats", documentStats(doc_));
    result.set("unit", Json::Value::string(doc_.unit));
    result.set("unit_scale", Json::Value::number(doc_.unit_scale));
    result.set("profile", Json::Value::string(profile));
    Json::Value objectsJson = Json::Value::array();
    Json::Value materialsJson = Json::Value::array();
    for (const auto& [name, material] : doc_.materials) {
        (void)name;
        materialsJson.push(Json::Value::string(material.name));
    }
    if (!target.empty()) {
        const std::string objectName = resolveObjectName(doc_, target);
        if (objectName.empty()) {
            if (doc_.materials.count(target) != 0) {
                result.set("material", materialToJson(doc_.materials.at(target)));
                result.set("objects", objectsJson);
                result.set("materials", materialsJson);
                return ok(result);
            }
            return fail("NOT_FOUND", "target '" + target + "' does not exist");
        }
        objectsJson.push(objectSummary(doc_.objects.at(objectName)));
        result.set("target", Json::Value::string(objectName));
    } else {
        for (const auto& [name, object] : doc_.objects) {
            (void)name;
            objectsJson.push(objectSummary(object));
        }
    }
    result.set("objects", objectsJson);
    result.set("materials", materialsJson);
    if (args.find("history") && args.find("history")->asBool()) {
        Json::Value hist = Json::Value::object();
        hist.set("index", Json::Value::number(static_cast<double>(historyIndex_)));
        hist.set("count", Json::Value::number(static_cast<double>(history_.size())));
        hist.set("can_undo", Json::Value::boolean(historyIndex_ > 0));
        hist.set("can_redo", Json::Value::boolean(historyIndex_ + 1 < history_.size()));
        Json::Value cps = Json::Value::array();
        for (const auto& [name, checkpoint] : checkpoints_) {
            (void)checkpoint;
            cps.push(Json::Value::string(name));
        }
        hist.set("checkpoints", cps);
        result.set("history", hist);
    }
    return ok(result);
}

bool Session::applyProps(Document& doc, SceneObject& object, const Json::Value& props,
                         std::string& code, std::string& message) {
    if (!props.isObject()) { code = "INVALID_REQUEST"; message = "'props' must be an object"; return false; }
    auto assignMaterial = [&](const std::string& matName) -> bool {
        auto it = doc.materials.find(matName);
        if (it == doc.materials.end()) { code = "NOT_FOUND"; message = "material '" + matName + "' does not exist"; return false; }
        int slot = -1;
        for (std::size_t i = 0; i < object.mesh.materials.size(); ++i) {
            if (object.mesh.materials[i].name == matName) { slot = static_cast<int>(i); break; }
        }
        if (slot < 0) {
            object.mesh.materials.push_back(it->second);
            object.mesh.materials.back().name = matName;
            slot = static_cast<int>(object.mesh.materials.size() - 1);
        }
        std::vector<int> allFaces;
        for (std::size_t i = 0; i < object.mesh.faces.size(); ++i) allFaces.push_back(static_cast<int>(i));
        MeshKernel::assignMaterial(object.mesh, allFaces, slot);
        return true;
    };

    for (const auto& [key, value] : props.asObject()) {
        if (key == "visible") {
            if (!value.isBool()) { code = "INVALID_REQUEST"; message = "props.visible must be a boolean"; return false; }
            object.visible = value.asBool();
        } else if (key == "parent") {
            std::string parent;
            if (value.isString()) parent = value.asString();
            else if (!value.isNull()) { code = "INVALID_REQUEST"; message = "props.parent must be a string or null"; return false; }
            if (parent == object.name) { code = "CONFLICT"; message = "object cannot parent itself"; return false; }
            if (!parent.empty()) {
                if (doc.objects.count(parent) == 0) { code = "NOT_FOUND"; message = "parent '" + parent + "' does not exist"; return false; }
                std::string cursor = parent;
                while (!cursor.empty()) {
                    if (cursor == object.name) { code = "CONFLICT"; message = "parent assignment would create a hierarchy cycle"; return false; }
                    auto cit = doc.objects.find(cursor);
                    if (cit == doc.objects.end()) break;
                    cursor = cit->second.parent;
                }
            }
            if (!object.parent.empty()) {
                auto oldParent = doc.objects.find(object.parent);
                if (oldParent != doc.objects.end()) oldParent->second.children.erase(object.name);
            }
            object.parent = parent;
            if (!parent.empty()) doc.objects[parent].children.insert(object.name);
        } else if (key == "collection") {
            if (!value.isString()) { code = "INVALID_REQUEST"; message = "props.collection must be a string"; return false; }
            if (!object.collection.empty()) {
                auto old = doc.collections.find(object.collection);
                if (old != doc.collections.end()) old->second.erase(object.name);
            }
            object.collection = value.asString();
            if (!object.collection.empty()) doc.collections[object.collection].insert(object.name);
        } else if (key == "tags") {
            if (!value.isArray()) { code = "INVALID_REQUEST"; message = "props.tags must be an array of strings"; return false; }
            std::set<std::string> tags;
            for (const auto& tag : value.asArray()) {
                if (!tag.isString()) { code = "INVALID_REQUEST"; message = "props.tags must be an array of strings"; return false; }
                tags.insert(tag.asString());
            }
            object.tags = std::move(tags);
        } else if (key == "pivot") {
            if (!parseVec3(value, object.pivot)) { code = "INVALID_REQUEST"; message = "props.pivot must be [x,y,z]"; return false; }
        } else if (key == "sockets") {
            if (!value.isObject()) { code = "INVALID_REQUEST"; message = "props.sockets must be an object"; return false; }
            for (const auto& [socketName, socketValue] : value.asObject()) {
                const Json::Value* posValue = &socketValue;
                if (socketValue.isObject()) {
                    posValue = socketValue.find("position");
                    if (!posValue) posValue = socketValue.find("at");
                }
                Vec3 pos;
                if (!posValue || !parseVec3(*posValue, pos)) {
                    code = "INVALID_REQUEST"; message = "socket '" + socketName + "' must be [x,y,z]"; return false;
                }
                object.sockets[socketName] = pos;
            }
        } else if (key == "material") {
            if (!value.isString()) { code = "INVALID_REQUEST"; message = "props.material must be a string"; return false; }
            if (!assignMaterial(value.asString())) return false;
        } else if (key == "modifiers") {
            if (!value.isArray()) { code = "INVALID_REQUEST"; message = "props.modifiers must be an array"; return false; }
            MeshKernel::ModifierStack stack;
            for (const auto& entry : value.asArray()) {
                if (!entry.isObject()) { code = "INVALID_REQUEST"; message = "each modifier must be an object"; return false; }
                const std::string modType = stringField(entry, "type");
                if (modType.empty()) { code = "INVALID_REQUEST"; message = "modifier requires 'type'"; return false; }
                std::string modName = stringField(entry, "name");
                Json::Value params = Json::Value::object();
                if (const Json::Value* p = entry.find("params"); p && p->isObject()) params = *p;
                if (const Json::Value* p = entry.find("args"); p && p->isObject()) {
                    for (const auto& [pk, pv] : p->asObject()) params.set(pk, pv);
                }
                for (const auto& [pk, pv] : entry.asObject()) {
                    if (pk == "type" || pk == "name" || pk == "params" || pk == "args" || pk == "enabled") continue;
                    params.set(pk, pv);
                }
                std::string modError;
                std::string addedName;
                if (!MeshKernel::addModifier(stack, modType, params, modName, &modError, &addedName)) {
                    code = "ARGUMENT_ERROR"; message = modError; return false;
                }
                if (const Json::Value* enabled = entry.find("enabled"); enabled && enabled->isBool()) {
                    MeshKernel::setModifierEnabled(stack, addedName, enabled->asBool(), nullptr);
                }
            }
            object.modifiers = std::move(stack);
        } else if (key == "move" || key == "translate") {
            Vec3 v;
            if (!parseVec3(value, v)) { code = "INVALID_REQUEST"; message = "props." + key + " must be [x,y,z]"; return false; }
            MeshKernel::moveMesh(object.mesh, v);
        } else if (key == "rot" || key == "rotate") {
            Vec3 v;
            if (!parseVec3(value, v)) { code = "INVALID_REQUEST"; message = "props." + key + " must be [x,y,z] degrees"; return false; }
            MeshKernel::rotateMesh(object.mesh, v, object.pivot);
        } else if (key == "scale") {
            Vec3 s{1, 1, 1};
            if (value.isNumber()) { const double d = value.asNumber(); s = {d, d, d}; }
            else if (!parseVec3(value, s)) { code = "INVALID_REQUEST"; message = "props.scale must be a number or [x,y,z]"; return false; }
            MeshKernel::scaleMesh(object.mesh, s, object.pivot);
        } else if (key == "mirror") {
            if (!value.isString() || value.asString().size() != 1) { code = "INVALID_REQUEST"; message = "props.mirror must be x, y or z"; return false; }
            MeshKernel::mirrorMesh(object.mesh, value.asString()[0]);
        } else if (key == "snap") {
            double step = 0.01;
            if (value.isNumber()) step = value.asNumber();
            else if (!value.isBool()) { code = "INVALID_REQUEST"; message = "props.snap must be a number or boolean"; return false; }
            MeshKernel::snapMesh(object.mesh, step);
        } else if (key == "on" || key == "align_z0") {
            if (!value.isBool()) { code = "INVALID_REQUEST"; message = "props." + key + " must be a boolean"; return false; }
            if (value.asBool()) MeshKernel::alignZ0(object.mesh);
        } else if (key == "align") {
            if (!value.isObject()) { code = "INVALID_REQUEST"; message = "props.align must be an object"; return false; }
            const std::string axis = stringField(value, "axis");
            const std::string mode = stringField(value, "mode");
            if (axis.size() != 1) { code = "INVALID_REQUEST"; message = "props.align.axis must be x, y or z"; return false; }
            double targetValue = 0.0;
            if (const Json::Value* tv = value.find("target"); tv && tv->isNumber()) targetValue = tv->asNumber();
            MeshKernel::alignMesh(object.mesh, axis[0], mode.empty() ? "min" : mode, targetValue);
        } else {
            code = "INVALID_REQUEST"; message = "unknown property '" + key + "'"; return false;
        }
    }
    return true;
}

bool Session::applyOps(Document& doc, const std::string& objectName, const Json::Value& ops,
                       std::string& code, std::string& message) {
    if (!ops.isArray()) { code = "INVALID_REQUEST"; message = "'ops' must be an array"; return false; }
    for (const Json::Value& entry : ops.asArray()) {
        if (entry.isString()) {
            Document next = doc;
            Lang::RuntimeState tempState = state_;
            tempState.currentObject = objectName;
            std::vector<std::pair<std::string, std::string>> pending;
            Json::Value scriptError;
            if (!applyScript(entry.asString(), next, tempState, pending, scriptError)) {
                code = scriptError.at("error").at("code").asString();
                message = scriptError.at("error").at("message").asString();
                return false;
            }
            doc = std::move(next);
            continue;
        }
        if (!entry.isObject()) { code = "INVALID_REQUEST"; message = "each op must be a string or object"; return false; }
        std::string op = stringField(entry, "op");
        if (op.empty()) op = stringField(entry, "action");
        if (op.empty()) op = stringField(entry, "type");
        if (op.empty()) { code = "INVALID_REQUEST"; message = "op object requires 'op'"; return false; }
        auto objIt = doc.objects.find(objectName);
        if (objIt == doc.objects.end()) { code = "NOT_FOUND"; message = "object '" + objectName + "' does not exist"; return false; }
        SceneObject& object = objIt->second;

        if (op == "move" || op == "translate") {
            const Json::Value* v = entry.find("vector");
            if (!v) v = entry.find("offset");
            if (!v) v = entry.find("value");
            if (!v) v = entry.find("position");
            Vec3 vec;
            if (!v || !parseVec3(*v, vec)) { code = "INVALID_REQUEST"; message = op + " requires a [x,y,z] vector"; return false; }
            MeshKernel::moveMesh(object.mesh, vec);
        } else if (op == "rot" || op == "rotate") {
            const Json::Value* v = entry.find("degrees");
            if (!v) v = entry.find("value");
            if (!v) v = entry.find("vector");
            Vec3 vec;
            if (!v || !parseVec3(*v, vec)) { code = "INVALID_REQUEST"; message = op + " requires [x,y,z] degrees"; return false; }
            MeshKernel::rotateMesh(object.mesh, vec, object.pivot);
        } else if (op == "scale") {
            const Json::Value* v = entry.find("value");
            if (!v) v = entry.find("scale");
            if (!v) v = entry.find("vector");
            if (!v) { code = "INVALID_REQUEST"; message = "scale requires a value"; return false; }
            Vec3 s{1, 1, 1};
            if (v->isNumber()) { const double d = v->asNumber(); s = {d, d, d}; }
            else if (!parseVec3(*v, s)) { code = "INVALID_REQUEST"; message = "scale must be a number or vector"; return false; }
            MeshKernel::scaleMesh(object.mesh, s, object.pivot);
        } else if (op == "mirror") {
            const Json::Value* v = entry.find("axis");
            if (!v || !v->isString() || v->asString().size() != 1) { code = "INVALID_REQUEST"; message = "mirror requires axis x|y|z"; return false; }
            MeshKernel::mirrorMesh(object.mesh, v->asString()[0]);
        } else if (op == "on") {
            bool on = true;
            if (const Json::Value* v = entry.find("value"); v && v->isBool()) on = v->asBool();
            if (on) MeshKernel::alignZ0(object.mesh);
        } else if (op == "align_z0") {
            MeshKernel::alignZ0(object.mesh);
        } else if (op == "snap") {
            double step = 0.01;
            if (const Json::Value* v = entry.find("step"); v && v->isNumber()) step = v->asNumber();
            else if (const Json::Value* v2 = entry.find("value"); v2 && v2->isNumber()) step = v2->asNumber();
            MeshKernel::snapMesh(object.mesh, step);
        } else if (op == "align") {
            const Json::Value* axisV = entry.find("axis");
            const Json::Value* modeV = entry.find("mode");
            const std::string axis = axisV && axisV->isString() ? axisV->asString() : "";
            const std::string mode = modeV && modeV->isString() ? modeV->asString() : "min";
            double tv = 0.0;
            if (const Json::Value* t = entry.find("target"); t && t->isNumber()) tv = t->asNumber();
            if (axis.size() != 1) { code = "INVALID_REQUEST"; message = "align requires axis x|y|z"; return false; }
            MeshKernel::alignMesh(object.mesh, axis[0], mode, tv);
        } else if (op == "material" || op == "assign_material") {
            const Json::Value* mv = entry.find("material");
            if (!mv) mv = entry.find("name");
            if (!mv) mv = entry.find("value");
            if (!mv || !mv->isString()) { code = "INVALID_REQUEST"; message = "material op requires 'material' name"; return false; }
            Json::Value props = Json::Value::object();
            props.set("material", *mv);
            if (!applyProps(doc, object, props, code, message)) return false;
        } else if (op == "visible" || op == "set_visible") {
            const Json::Value* v = entry.find("value");
            if (!v) v = entry.find("visible");
            if (!v || !v->isBool()) { code = "INVALID_REQUEST"; message = "visible requires boolean value"; return false; }
            object.visible = v->asBool();
        } else if (op == "parent" || op == "set_parent" || op == "unparent") {
            Json::Value props = Json::Value::object();
            if (op == "unparent") props.set("parent", Json::Value::null());
            else {
                const Json::Value* pv = entry.find("parent");
                if (!pv) pv = entry.find("value");
                if (!pv) { code = "INVALID_REQUEST"; message = "parent requires 'parent'"; return false; }
                props.set("parent", *pv);
            }
            if (!applyProps(doc, object, props, code, message)) return false;
        } else if (op == "collection" || op == "tag" || op == "untag" || op == "pivot" || op == "sockets") {
            Json::Value props = Json::Value::object();
            if (op == "collection") {
                const Json::Value* cv = entry.find("value");
                if (!cv) cv = entry.find("collection");
                if (!cv) cv = entry.find("name");
                if (!cv || !cv->isString()) { code = "INVALID_REQUEST"; message = "collection requires name"; return false; }
                props.set("collection", *cv);
            } else if (op == "tag") {
                const Json::Value* tv = entry.find("tag");
                if (!tv) tv = entry.find("value");
                if (!tv || !tv->isString()) { code = "INVALID_REQUEST"; message = "tag requires string"; return false; }
                object.tags.insert(tv->asString());
            } else if (op == "untag") {
                const Json::Value* tv = entry.find("tag");
                if (!tv) tv = entry.find("value");
                if (!tv || !tv->isString()) { code = "INVALID_REQUEST"; message = "untag requires string"; return false; }
                object.tags.erase(tv->asString());
            } else if (op == "pivot") {
                const Json::Value* pv = entry.find("value");
                if (!pv) pv = entry.find("pivot");
                if (!pv || !parseVec3(*pv, object.pivot)) { code = "INVALID_REQUEST"; message = "pivot requires [x,y,z]"; return false; }
            } else {
                const Json::Value* sv = entry.find("sockets");
                if (!sv) sv = entry.find("value");
                if (!sv || !sv->isObject()) { code = "INVALID_REQUEST"; message = "sockets requires object map"; return false; }
                props.set("sockets", *sv);
            }
            if (!props.asObject().empty() && !applyProps(doc, object, props, code, message)) return false;
        } else if (op == "modifier" || op == "add_modifier") {
            std::string modType = stringField(entry, "modifier");
            if (modType.empty()) modType = stringField(entry, "modifier_type");
            if (modType.empty()) modType = stringField(entry, "mod");
            if (modType.empty() && op == "add_modifier") modType = stringField(entry, "type");
            std::string modName = stringField(entry, "name");
            Json::Value params = Json::Value::object();
            if (const Json::Value* p = entry.find("params"); p && p->isObject()) params = *p;
            for (const auto& [k, v] : entry.asObject()) {
                if (k == "op" || k == "action" || k == "modifier" || k == "modifier_type" ||
                    k == "mod" || k == "type" || k == "name" || k == "params") continue;
                params.set(k, v);
            }
            if (modType.empty()) { code = "INVALID_REQUEST"; message = "modifier op requires modifier type"; return false; }
            std::string modError;
            if (!MeshKernel::addModifier(object.modifiers, modType, params, modName, &modError, nullptr)) {
                code = "ARGUMENT_ERROR"; message = modError; return false;
            }
        } else if (op == "update_modifier") {
            const std::string modName = stringField(entry, "name");
            Json::Value params = Json::Value::object();
            if (const Json::Value* p = entry.find("params"); p && p->isObject()) params = *p;
            for (const auto& [k, v] : entry.asObject()) {
                if (k == "op" || k == "action" || k == "name" || k == "params") continue;
                params.set(k, v);
            }
            std::string modError;
            if (!MeshKernel::updateModifier(object.modifiers, modName, params, &modError)) {
                code = modError.find("not found") != std::string::npos ? "NOT_FOUND" : "ARGUMENT_ERROR";
                message = modError; return false;
            }
        } else if (op == "remove_modifier") {
            const std::string modName = stringField(entry, "name");
            std::string modError;
            if (!MeshKernel::removeModifier(object.modifiers, modName, &modError)) {
                code = "NOT_FOUND"; message = modError; return false;
            }
        } else if (op == "reorder_modifier") {
            const std::string modName = stringField(entry, "name");
            int index = 0;
            if (const Json::Value* iv = entry.find("index"); iv && iv->isNumber()) index = static_cast<int>(std::lround(iv->asNumber()));
            else if (const Json::Value* iv = entry.find("to"); iv && iv->isNumber()) index = static_cast<int>(std::lround(iv->asNumber()));
            else if (const Json::Value* iv = entry.find("order"); iv && iv->isNumber()) index = static_cast<int>(std::lround(iv->asNumber()));
            std::string modError;
            if (!MeshKernel::reorderModifier(object.modifiers, modName, index, &modError)) {
                code = "ARGUMENT_ERROR"; message = modError; return false;
            }
        } else if (op == "toggle_modifier" || op == "set_modifier_enabled") {
            const std::string modName = stringField(entry, "name");
            bool enabled = true;
            if (const Json::Value* ev = entry.find("enabled"); ev && ev->isBool()) enabled = ev->asBool();
            else if (const Json::Value* ev = entry.find("value"); ev && ev->isBool()) enabled = ev->asBool();
            std::string modError;
            if (!MeshKernel::setModifierEnabled(object.modifiers, modName, enabled, &modError)) {
                code = "NOT_FOUND"; message = modError; return false;
            }
        } else if (op == "apply_modifiers") {
            MeshKernel::Mesh evaluated;
            std::string modError;
            if (!MeshKernel::applyModifiers(object.mesh, object.modifiers, evaluated, &modError)) {
                code = "EVAL_ERROR"; message = modError; return false;
            }
            object.mesh = std::move(evaluated);
            object.modifiers.modifiers.clear();
        } else if (op == "uv_project" || op == "uv_box") {
            const std::string axis = stringField(entry, "axis");
            double scale = 1.0;
            if (const Json::Value* sv = entry.find("scale"); sv && sv->isNumber()) scale = sv->asNumber();
            Vec2 offset{};
            if (const Json::Value* ov = entry.find("offset"); ov && ov->isArray() && ov->asArray().size() == 2) {
                offset = {ov->asArray()[0].asNumber(), ov->asArray()[1].asNumber()};
            }
            if (op == "uv_box" || axis.empty()) MeshKernel::boxProjectUV(object.mesh, scale, offset);
            else MeshKernel::planarProjectUV(object.mesh, axis[0], scale, offset);
        } else if (op == "uv_scale") {
            const Json::Value* v = entry.find("value");
            if (!v) v = entry.find("scale");
            Vec2 s{1, 1};
            if (v && v->isNumber()) s = {v->asNumber(), v->asNumber()};
            else if (v && v->isArray() && v->asArray().size() == 2) s = {v->asArray()[0].asNumber(), v->asArray()[1].asNumber()};
            else { code = "INVALID_REQUEST"; message = "uv_scale requires number or [u,v]"; return false; }
            MeshKernel::scaleUVs(object.mesh, s);
        } else {
            code = "INVALID_REQUEST"; message = "unknown update op '" + op + "'"; return false;
        }
    }
    return true;
}

Json::Value Session::update(const Json::Value& args) {
    Json::Value err;
    if (!rejectUnknown(args, {"target", "props", "ops"}, "update", err)) return err;
    std::string target;
    Json::Value reqErr;
    if (!requireStringField(args, "target", target, reqErr)) {
        Json::Value e = reqErr.find("error") ? *reqErr.find("error") : invalidError("missing target");
        return envelopeError(e);
    }
    const Json::Value* props = args.find("props");
    const Json::Value* ops = args.find("ops");
    if (props && !props->isObject()) return fail("INVALID_REQUEST", "'props' must be an object");
    if (ops && !ops->isArray()) return fail("INVALID_REQUEST", "'ops' must be an array");
    Document next = doc_;
    std::string code, message;
    if (target == "document" || target == "scene" || target == "settings" || target.empty()) {
        if (ops) return fail("INVALID_REQUEST", "ops require an object target");
        if (props) {
            for (const auto& [key, value] : props->asObject()) {
                if (key == "profile") {
                    if (!value.isString() || (value.asString() != "prop" && value.asString() != "vehicle" &&
                                              value.asString() != "building" && value.asString() != "kit" &&
                                              value.asString() != "cad")) {
                        return fail("INVALID_REQUEST", "invalid profile");
                    }
                    next.profile = value.asString();
                } else if (key == "overrides") {
                    if (!value.isObject()) return fail("INVALID_REQUEST", "overrides must be an object");
                    next.overrides = value;
                } else if (key == "units" || key == "unit") {
                    if (!value.isString()) return fail("INVALID_REQUEST", "units must be a string");
                    const std::string u = value.asString();
                    if (u != "mm" && u != "cm" && u != "m" && u != "in" && u != "ft") return fail("INVALID_REQUEST", "invalid units");
                    next.unit = u;
                    next.unit_scale = unitScaleFactor(u);
                } else {
                    return fail("INVALID_REQUEST", "unknown document property '" + key + "'");
                }
            }
        }
    } else {
        const std::string objectName = resolveObjectName(next, target);
        if (!objectName.empty()) {
            SceneObject& object = next.objects[objectName];
            if (props && !applyProps(next, object, *props, code, message)) return fail(code, message);
            if (ops && !applyOps(next, objectName, *ops, code, message)) return fail(code, message);
        } else if (next.materials.count(target) != 0) {
            if (ops) return fail("INVALID_REQUEST", "ops require an object target");
            MeshKernel::Material& mat = next.materials[target];
            if (props) {
                for (const auto& [key, value] : props->asObject()) {
                    if (key == "color" || key == "base_color") {
                        if (!parseMaterialColor(value, mat.base_color)) return fail("ARGUMENT_ERROR", "invalid material color");
                    } else if (key == "emissive") {
                        if (!parseMaterialColor(value, mat.emissive)) return fail("ARGUMENT_ERROR", "invalid emissive color");
                    } else if (key == "metallic" && value.isNumber()) mat.metallic = value.asNumber();
                    else if (key == "roughness" && value.isNumber()) mat.roughness = value.asNumber();
                    else if (key == "alpha" && value.isNumber()) mat.alpha = value.asNumber();
                    else if (key == "name" && value.isString()) {
                        const std::string newName = value.asString();
                        if (newName.empty() || next.materials.count(newName) != 0) return fail("CONFLICT", "material name unavailable");
                        next.materials[newName] = mat;
                        next.materials[newName].name = newName;
                        next.materials.erase(target);
                        mat = next.materials[newName];
                    } else return fail("INVALID_REQUEST", "unknown or invalid material property '" + key + "'");
                }
            }
        } else {
            return fail("NOT_FOUND", "target '" + target + "' does not exist");
        }
    }
    Json::Value changed = diffChanged(doc_, next);
    doc_ = std::move(next);
    pushHistory();
    Json::Value result = Json::Value::object();
    result.set("changed", changed);
    result.set("stats", documentStats(doc_));
    result.set("warnings", Json::Value::array());
    return ok(result);
}

Json::Value Session::remove(const Json::Value& args) {
    Json::Value err;
    if (!rejectUnknown(args, {"target"}, "delete", err)) return err;
    std::string target;
    Json::Value reqErr;
    if (!requireStringField(args, "target", target, reqErr)) {
        Json::Value e = reqErr.find("error") ? *reqErr.find("error") : invalidError("missing target");
        return envelopeError(e);
    }
    Document next = doc_;
    Json::Value changed = Json::Value::array();
    const std::string objectName = resolveObjectName(next, target);
    if (!objectName.empty()) {
        auto it = next.objects.find(objectName);
        SceneObject object = it->second;
        if (!object.parent.empty()) {
            auto pit = next.objects.find(object.parent);
            if (pit != next.objects.end()) pit->second.children.erase(objectName);
        }
        for (const std::string& child : object.children) {
            auto cit = next.objects.find(child);
            if (cit != next.objects.end()) cit->second.parent.clear();
        }
        if (!object.collection.empty()) {
            auto cit = next.collections.find(object.collection);
            if (cit != next.collections.end()) cit->second.erase(objectName);
        }
        for (auto& [name, other] : next.objects) {
            (void)name;
            if (other.collision_source == objectName) other.collision_source.clear();
        }
        next.objects.erase(it);
        changed.push(Json::Value::string(objectName));
    } else if (next.materials.count(target) != 0) {
        bool inUse = false;
        for (const auto& [name, object] : next.objects) {
            (void)name;
            for (const auto& material : object.mesh.materials) {
                if (material.name == target) { inUse = true; break; }
            }
            if (inUse) break;
        }
        if (inUse) return fail("CONFLICT", "material '" + target + "' is in use");
        next.materials.erase(target);
        changed.push(Json::Value::string(target));
    } else {
        return fail("NOT_FOUND", "target '" + target + "' does not exist");
    }
    doc_ = std::move(next);
    pushHistory();
    Json::Value result = Json::Value::object();
    result.set("changed", changed);
    result.set("stats", documentStats(doc_));
    result.set("warnings", Json::Value::array());
    return ok(result);
}

Json::Value Session::run(const Json::Value& args) {
    Json::Value err;
    if (!rejectUnknown(args, {"script", "file", "command", "name"}, "run", err)) return err;
    const Json::Value* scriptV = args.find("script");
    const Json::Value* fileV = args.find("file");
    const Json::Value* commandV = args.find("command");
    const Json::Value* nameV = args.find("name");
    if (scriptV && !scriptV->isString()) return fail("INVALID_REQUEST", "'script' must be a string");
    if (fileV && !fileV->isString()) return fail("INVALID_REQUEST", "'file' must be a string");
    if (commandV && !commandV->isString()) return fail("INVALID_REQUEST", "'command' must be a string");
    if (nameV && !nameV->isString()) return fail("INVALID_REQUEST", "'name' must be a string");
    if (commandV) {
        if (scriptV || fileV) return fail("INVALID_REQUEST", "command cannot be combined with script/file");
        const std::string command = commandV->asString();
        const std::string name = nameV ? nameV->asString() : "";
        if (command != "undo" && command != "redo" && command != "checkpoint" &&
            command != "rollback" && command != "reset") {
            return fail("INVALID_REQUEST", "unknown history command '" + command + "'");
        }
        if ((command == "checkpoint" || command == "rollback") && name.empty()) {
            return fail("ARGUMENT_ERROR", command + " requires 'name'");
        }
        if (command == "rollback" && checkpoints_.count(name) == 0) {
            return fail("NOT_FOUND", "checkpoint '" + name + "' not found");
        }
        Document before = doc_;
        std::string histErr;
        if (!historyCommand(command, name, histErr)) return fail("NOT_FOUND", histErr);
        Json::Value result = Json::Value::object();
        result.set("changed", diffChanged(before, doc_));
        result.set("stats", documentStats(doc_));
        result.set("warnings", Json::Value::array());
        return ok(result);
    }
    if ((scriptV != nullptr) == (fileV != nullptr)) {
        return fail("INVALID_REQUEST", "run requires exactly one of 'script', 'file' or 'command'");
    }
    std::string script;
    if (fileV) {
        std::string resolved;
        std::string ioError;
        if (!resolveConfinedPath(root_, fileV->asString(), resolved, ioError)) return fail("IO_ERROR", ioError);
        std::ifstream in(resolved, std::ios::binary);
        if (!in) return fail("IO_ERROR", "cannot open script file '" + fileV->asString() + "'");
        script.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    } else {
        script = scriptV->asString();
    }
    if (script.find_first_not_of(" \t\r\n") == std::string::npos) {
        return fail("PARSE_ERROR", "script is empty");
    }
    Document before = doc_;
    Document next = doc_;
    Lang::RuntimeState nextState = state_;
    std::size_t workIndex = historyIndex_;
    std::map<std::string, Document> localCheckpoints = checkpoints_;
    bool needsPush = false;
    nextState.history = [&](const std::string& cmd, const std::string& arg,
                            std::string& historyError) -> bool {
        historyError.clear();
        if (cmd == "undo") {
            if (workIndex == 0) { historyError = "nothing to undo"; return false; }
            --workIndex;
            next = history_[workIndex];
            return true;
        }
        if (cmd == "redo") {
            if (workIndex + 1 >= history_.size()) { historyError = "nothing to redo"; return false; }
            ++workIndex;
            next = history_[workIndex];
            return true;
        }
        if (cmd == "checkpoint") {
            if (arg.empty()) { historyError = "checkpoint requires a name"; return false; }
            localCheckpoints[arg] = next;
            return true;
        }
        if (cmd == "rollback") {
            auto it = localCheckpoints.find(arg);
            if (it == localCheckpoints.end()) {
                historyError = "checkpoint '" + arg + "' not found";
                return false;
            }
            next = it->second;
            needsPush = true;
            return true;
        }
        if (cmd == "reset") {
            next = Document{};
            needsPush = true;
            return true;
        }
        historyError = "unknown history command '" + cmd + "'";
        return false;
    };
    const Lang::EvalOutcome outcome = Lang::evaluate(script, next, nextState);
    if (!outcome.ok) return fail(outcome.error);
    historyIndex_ = workIndex;
    checkpoints_ = std::move(localCheckpoints);
    doc_ = std::move(next);
    state_ = std::move(nextState);
    const bool atHistoryDoc = historyIndex_ < history_.size() &&
                              history_[historyIndex_].stateHash() == doc_.stateHash();
    if (needsPush || !atHistoryDoc) pushHistory();
    // If a script modified state without changing geometry (bindings/macros), it
    // still counts as a successful call but does not need a document checkpoint.
    Json::Value result = Json::Value::object();
    result.set("changed", diffChanged(before, doc_));
    result.set("stats", documentStats(doc_));
    result.set("warnings", Json::Value::array());
    return ok(result);
}

Json::Value Session::render(const Json::Value& args) {
    Json::Value err;
    if (!rejectUnknown(args, {"path", "target", "view", "mode", "background", "smooth", "size", "perspective",
                              "transparent", "section_axis", "section_pos"}, "render", err)) return err;
    std::string path;
    Json::Value reqErr;
    if (!requireStringField(args, "path", path, reqErr)) {
        Json::Value e = reqErr.find("error") ? *reqErr.find("error") : invalidError("missing path");
        return envelopeError(e);
    }
    if (path.empty()) return fail("INVALID_REQUEST", "path cannot be empty");
    Render::Options opts;
    if (const Json::Value* v = args.find("view"); v) {
        if (!v->isString()) return fail("INVALID_REQUEST", "'view' must be a string");
        opts.view = v->asString();
        if (opts.view != "quad" && opts.view != "front" && opts.view != "back" &&
            opts.view != "left" && opts.view != "right" && opts.view != "top" &&
            opts.view != "bottom" && opts.view != "iso") {
            return fail("INVALID_REQUEST", "unknown view '" + opts.view + "'");
        }
    }
    if (const Json::Value* v = args.find("mode"); v) {
        if (!v->isString()) return fail("INVALID_REQUEST", "'mode' must be a string");
        opts.mode = v->asString();
        if (opts.mode != "shaded" && opts.mode != "clay" && opts.mode != "wire" &&
            opts.mode != "uv" && opts.mode != "normals" && opts.mode != "material_id" &&
            opts.mode != "section") {
            return fail("INVALID_REQUEST", "unknown mode '" + opts.mode + "'");
        }
    }
    if (const Json::Value* v = args.find("size"); v) {
        if (!v->isNumber()) return fail("INVALID_REQUEST", "'size' must be an integer");
        const double d = v->asNumber();
        if (!std::isfinite(d) || std::floor(d) != d) return fail("INVALID_REQUEST", "'size' must be an integer");
        const int size = static_cast<int>(d);
        if (size < 16 || size > 4096) return fail("INVALID_REQUEST", "'size' must be between 16 and 4096");
        opts.width = size;
        opts.height = size;
    }
    if (const Json::Value* v = args.find("background"); v) {
        if (!v->isString()) return fail("INVALID_REQUEST", "'background' must be a string");
        opts.background = v->asString();
        if (opts.background != "dark" && opts.background != "studio") {
            return fail("INVALID_REQUEST", "unknown background '" + opts.background + "'");
        }
    }
    if (const Json::Value* v = args.find("smooth"); v) {
        if (!v->isBool()) return fail("INVALID_REQUEST", "'smooth' must be a boolean");
        opts.smooth = v->asBool();
    }
    if (const Json::Value* v = args.find("perspective"); v) {
        if (!v->isBool()) return fail("INVALID_REQUEST", "'perspective' must be a boolean");
        opts.perspective = v->asBool();
    }
    if (const Json::Value* v = args.find("transparent"); v) {
        if (!v->isBool()) return fail("INVALID_REQUEST", "'transparent' must be a boolean");
        opts.transparent = v->asBool();
    }
    if (const Json::Value* v = args.find("section_axis"); v) {
        if (!v->isString() || v->asString().size() != 1 ||
            (v->asString()[0] != 'x' && v->asString()[0] != 'y' && v->asString()[0] != 'z')) {
            return fail("INVALID_REQUEST", "'section_axis' must be x, y or z");
        }
        opts.section_axis = v->asString()[0];
        opts.has_section_axis = true;
    }
    if (const Json::Value* v = args.find("section_pos"); v) {
        if (!v->isNumber()) return fail("INVALID_REQUEST", "'section_pos' must be a number");
        opts.section_pos = v->asNumber();
    }
    if (const Json::Value* v = args.find("target"); v) {
        if (!v->isString()) return fail("INVALID_REQUEST", "'target' must be a string");
        const std::string resolved = resolveObjectName(doc_, v->asString());
        if (resolved.empty()) return fail("NOT_FOUND", "target '" + v->asString() + "' does not exist");
        opts.target = resolved;
    }
    std::string resolvedPath;
    std::string ioError;
    if (!resolveConfinedPath(root_, path, resolvedPath, ioError)) return fail("IO_ERROR", ioError);
    const Render::Result rendered = Render::renderDocument(doc_, opts);
    if (!rendered.ok) return fail("EVAL_ERROR", rendered.error.empty() ? "render failed" : rendered.error);
    const std::string pngBytes(rendered.png.begin(), rendered.png.end());
    if (!atomicWriteFile(resolvedPath, pngBytes, ioError)) return fail("IO_ERROR", ioError);
    Json::Value result = Json::Value::object();
    result.set("path", Json::Value::string(resolvedPath));
    result.set("view", Json::Value::string(rendered.view.empty() ? opts.view : rendered.view));
    result.set("mode", Json::Value::string(rendered.mode.empty() ? opts.mode : rendered.mode));
    result.set("width", Json::Value::number(static_cast<double>(rendered.image.width)));
    result.set("height", Json::Value::number(static_cast<double>(rendered.image.height)));
    result.set("size", Json::Value::number(static_cast<double>(opts.width)));
    result.set("transparent", Json::Value::boolean(opts.transparent));
    result.set("perspective", Json::Value::boolean(opts.perspective));
    result.set("bytes", Json::Value::number(static_cast<double>(rendered.png.size())));
    result.set("hash", Json::Value::string(fnv1a64Hex(pngBytes)));
    result.set("backend", Json::Value::string("cpu"));
    Json::Value stats = Json::Value::object();
    stats.set("backend", Json::Value::string("cpu"));
    stats.set("width", Json::Value::number(static_cast<double>(rendered.image.width)));
    stats.set("height", Json::Value::number(static_cast<double>(rendered.image.height)));
    stats.set("bytes", Json::Value::number(static_cast<double>(rendered.png.size())));
    stats.set("hash", Json::Value::string(fnv1a64Hex(pngBytes)));
    result.set("stats", stats);
    return ok(result);
}

Json::Value Session::exportFile(const Json::Value& args) {
    Json::Value err;
    if (!rejectUnknown(args, {"format", "path", "target", "triangulate", "units", "y_up", "instance"}, "export", err)) return err;
    std::string format, path;
    Json::Value reqErr;
    if (!requireStringField(args, "format", format, reqErr)) {
        Json::Value e = reqErr.find("error") ? *reqErr.find("error") : invalidError("missing format");
        return envelopeError(e);
    }
    if (!requireStringField(args, "path", path, reqErr)) {
        Json::Value e = reqErr.find("error") ? *reqErr.find("error") : invalidError("missing path");
        return envelopeError(e);
    }
    if (format != "glb" && format != "gltf" && format != "obj" && format != "stl" &&
        format != "stl_ascii" && format != "native") {
        return fail("INVALID_REQUEST", "unknown export format '" + format + "'");
    }
    IO::Options opts;
    if (const Json::Value* v = args.find("target"); v) {
        if (!v->isString()) return fail("INVALID_REQUEST", "'target' must be a string");
        const std::string resolved = resolveObjectName(doc_, v->asString());
        if (resolved.empty()) return fail("NOT_FOUND", "target '" + v->asString() + "' does not exist");
        opts.target = resolved;
    }
    if (const Json::Value* v = args.find("triangulate"); v) {
        if (!v->isBool()) return fail("INVALID_REQUEST", "'triangulate' must be a boolean");
        opts.triangulate = v->asBool();
    }
    if (const Json::Value* v = args.find("units"); v) {
        if (!v->isString()) return fail("INVALID_REQUEST", "'units' must be a string");
        const std::string units = v->asString();
        if (units != "mm" && units != "cm" && units != "m" && units != "in" && units != "ft") {
            return fail("INVALID_REQUEST", "invalid units '" + units + "'");
        }
        opts.units = units;
    }
    if (const Json::Value* v = args.find("y_up"); v) {
        if (!v->isBool()) return fail("INVALID_REQUEST", "'y_up' must be a boolean");
        opts.yUp = v->asBool();
    }
    if (const Json::Value* v = args.find("instance"); v) {
        if (!v->isBool()) return fail("INVALID_REQUEST", "'instance' must be a boolean");
        opts.instance = v->asBool();
    }
    if (doc_.profile == "cad") {
        const auto findings = validateDocument(doc_, doc_.profile, doc_.overrides);
        int errorCount = 0;
        std::string first;
        for (const Finding& finding : findings) {
            if (finding.severity != Severity::Error) continue;
            if (errorCount == 0) {
                first = finding.entity + " (" + finding.rule + ")";
            }
            ++errorCount;
        }
        if (errorCount > 0) {
            return fail("VALIDATION_FAILED",
                        "CAD mode blocks export: " + std::to_string(errorCount) +
                            " error(s), first: " + first);
        }
    }
    std::string resolvedPath;
    std::string ioError;
    if (!resolveConfinedPath(root_, path, resolvedPath, ioError)) return fail("IO_ERROR", ioError);
    IO::Result saved;
    if (!IO::save(doc_, resolvedPath, format, opts, saved)) {
        return fail("IO_ERROR", saved.error.empty() ? "export failed" : saved.error);
    }
    Json::Value result = Json::Value::object();
    result.set("path", Json::Value::string(resolvedPath));
    result.set("format", Json::Value::string(format));
    result.set("bytes", Json::Value::number(static_cast<double>(saved.bytes)));
    result.set("state_hash", Json::Value::string(doc_.stateHash()));
    result.set("stats", documentStats(doc_));
    return ok(result);
}

Json::Value Session::spec(const Json::Value& args) {
    Json::Value err;
    if (!rejectUnknown(args, {"topic", "list"}, "spec", err)) return err;
    const Json::Value* topicV = args.find("topic");
    const Json::Value* listV = args.find("list");
    if (topicV && !topicV->isString()) return fail("INVALID_REQUEST", "'topic' must be a string");
    if (listV && !listV->isBool()) return fail("INVALID_REQUEST", "'list' must be a boolean");
    const bool list = listV && listV->asBool();
    const auto& texts = specTexts();
    if (topicV && !topicV->asString().empty()) {
        const std::string topic = topicV->asString();
        auto it = texts.find(topic);
        if (it == texts.end()) {
            std::string best;
            int bestDistance = 1000;
            for (const std::string& candidate : specTopics()) {
                const int d = levenshteinDistance(topic, candidate);
                if (d < bestDistance) { bestDistance = d; best = candidate; }
            }
            Json::Value e = Json::Value::object();
            e.set("code", Json::Value::string("NOT_FOUND"));
            e.set("message", Json::Value::string("unknown spec topic '" + topic + "'"));
            if (!best.empty() && bestDistance <= 2) e.set("suggestion", Json::Value::string(best));
            else if (!best.empty()) e.set("suggestion", Json::Value::string(best));
            return envelopeError(e);
        }
        Json::Value result = Json::Value::object();
        result.set("topic", Json::Value::string(topic));
        result.set("content", Json::Value::string(it->second));
        if (list) {
            Json::Value topics = Json::Value::array();
            for (const std::string& t : specTopics()) topics.push(Json::Value::string(t));
            result.set("topics", topics);
        }
        return ok(result);
    }
    Json::Value topics = Json::Value::array();
    for (const std::string& t : specTopics()) topics.push(Json::Value::string(t));
    Json::Value result = Json::Value::object();
    result.set("topics", topics);
    result.set("content", Json::Value::string("Hypr-Pipe progressive documentation. Call spec with a topic: language, selectors, modifiers, materials, uv, game, render, io, limits, stdlib, grammar, skill."));
    return ok(result);
}

int runMcpServer(const std::string& root) {
    Session session(root);
    std::string line;
    auto emit = [](const Json::Value& response) {
        std::cout << response.dump() << "\n";
        std::cout.flush();
    };
    auto makeError = [](const Json::Value& id, int code, const std::string& message) {
        Json::Value out = Json::Value::object();
        out.set("jsonrpc", Json::Value::string("2.0"));
        out.set("id", id);
        Json::Value error = Json::Value::object();
        error.set("code", Json::Value::number(static_cast<double>(code)));
        error.set("message", Json::Value::string(message));
        out.set("error", error);
        return out;
    };
    while (std::getline(std::cin, line)) {
        if (line.find_first_not_of(" \t\r\n") == std::string::npos) continue;
        Json::Value request;
        std::string parseError;
        if (!Json::tryParse(line, request, parseError)) {
            emit(makeError(Json::Value::null(), -32700, "Parse error"));
            continue;
        }
        if (!request.isObject()) {
            emit(makeError(Json::Value::null(), -32600, "Invalid Request"));
            continue;
        }
        const Json::Value* idPtr = request.find("id");
        const bool hasId = idPtr != nullptr;
        const Json::Value id = hasId ? *idPtr : Json::Value::null();
        const Json::Value* jsonrpc = request.find("jsonrpc");
        const Json::Value* methodV = request.find("method");
        if (!jsonrpc || !jsonrpc->isString() || jsonrpc->asString() != "2.0" ||
            !methodV || !methodV->isString()) {
            emit(makeError(id, -32600, "Invalid Request"));
            continue;
        }
        const std::string method = methodV->asString();
        const Json::Value* params = request.find("params");
        if (!hasId && method.rfind("notifications/", 0) == 0) continue;
        if (method == "notifications/initialized") continue;
        if (method == "initialize") {
            const std::string protocolVersion =
                (params && params->isObject() && params->find("protocolVersion") &&
                 params->find("protocolVersion")->isString())
                    ? params->find("protocolVersion")->asString()
                    : "2024-11-05";
            Json::Value result = Json::Value::object();
            result.set("protocolVersion", Json::Value::string(protocolVersion));
            Json::Value capabilities = Json::Value::object();
            Json::Value toolsCap = Json::Value::object();
            toolsCap.set("listChanged", Json::Value::boolean(false));
            capabilities.set("tools", toolsCap);
            result.set("capabilities", capabilities);
            Json::Value serverInfo = Json::Value::object();
            serverInfo.set("name", Json::Value::string("hypr3d"));
            serverInfo.set("version", Json::Value::string(version()));
            result.set("serverInfo", serverInfo);
            Json::Value out = Json::Value::object();
            out.set("jsonrpc", Json::Value::string("2.0"));
            out.set("id", id);
            out.set("result", result);
            emit(out);
        } else if (method == "ping") {
            Json::Value out = Json::Value::object();
            out.set("jsonrpc", Json::Value::string("2.0"));
            out.set("id", id);
            out.set("result", Json::Value::object());
            emit(out);
        } else if (method == "tools/list") {
            Json::Value result = Json::Value::object();
            result.set("tools", toolDefinitions());
            Json::Value out = Json::Value::object();
            out.set("jsonrpc", Json::Value::string("2.0"));
            out.set("id", id);
            out.set("result", result);
            emit(out);
        } else if (method == "tools/call") {
            if (!params || !params->isObject()) {
                emit(makeError(id, -32602, "Invalid params"));
                continue;
            }
            const Json::Value* nameV = params->find("name");
            if (!nameV || !nameV->isString()) {
                emit(makeError(id, -32602, "Invalid params: missing tool name"));
                continue;
            }
            const std::string name = nameV->asString();
            const bool known = name == "create" || name == "read" || name == "update" ||
                               name == "delete" || name == "run" || name == "render" ||
                               name == "export" || name == "spec";
            if (!known) {
                emit(makeError(id, -32602, "Unknown tool: " + name));
                continue;
            }
            Json::Value arguments = Json::Value::object();
            if (const Json::Value* argsV = params->find("arguments"); argsV) {
                if (!argsV->isObject()) {
                    emit(makeError(id, -32602, "Invalid params: arguments must be an object"));
                    continue;
                }
                arguments = *argsV;
            }
            const Json::Value envelope = session.call(name, arguments);
            const bool isError = !(envelope.find("ok") && envelope.find("ok")->isBool() && envelope.find("ok")->asBool());
            Json::Value content = Json::Value::object();
            content.set("type", Json::Value::string("text"));
            content.set("text", Json::Value::string(envelope.dump()));
            Json::Value contents = Json::Value::array();
            contents.push(content);
            Json::Value result = Json::Value::object();
            result.set("content", contents);
            result.set("isError", Json::Value::boolean(isError));
            Json::Value out = Json::Value::object();
            out.set("jsonrpc", Json::Value::string("2.0"));
            out.set("id", id);
            out.set("result", result);
            emit(out);
        } else {
            emit(makeError(id, -32601, "Method not found"));
        }
    }
    return 0;
}

}  // namespace hypr3d
