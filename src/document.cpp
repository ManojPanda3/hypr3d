#include "hypr3d/document.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "hypr3d/util.hpp"
#include "hypr3d/validate.hpp"

namespace hypr3d {

namespace {

Json::Value vec2ToJson(const Vec2& v) {
    Json::Value arr = Json::Value::array();
    arr.push(Json::Value::number(v.x));
    arr.push(Json::Value::number(v.y));
    return arr;
}

Json::Value vec3ToJson(const Vec3& v) {
    Json::Value arr = Json::Value::array();
    arr.push(Json::Value::number(v.x));
    arr.push(Json::Value::number(v.y));
    arr.push(Json::Value::number(v.z));
    return arr;
}

bool readNumber(const Json::Value& obj, const char* key, double& out) {
    if (!obj.isObject()) return false;
    const Json::Value* value = obj.find(key);
    if (value == nullptr || !value->isNumber()) return false;
    out = value->asNumber();
    return true;
}

Vec3 readVec3(const Json::Value& obj, const char* key, const Vec3& fallback = {}) {
    if (!obj.isObject()) return fallback;
    const Json::Value* value = obj.find(key);
    if (value == nullptr || !value->isArray() || value->size() < 3) return fallback;
    const auto& arr = value->asArray();
    if (!arr[0].isNumber() || !arr[1].isNumber() || !arr[2].isNumber()) return fallback;
    return {arr[0].asNumber(), arr[1].asNumber(), arr[2].asNumber()};
}

Json::Value stackToJson(const MeshKernel::ModifierStack& stack) {
    Json::Value arr = Json::Value::array();
    for (const auto& modifier : stack.modifiers) {
        Json::Value entry = Json::Value::object();
        entry.set("enabled", Json::Value::boolean(modifier.enabled));
        entry.set("name", Json::Value::string(modifier.name));
        entry.set("params", modifier.params);
        entry.set("type", Json::Value::string(modifier.type));
        entry.set("has_operand", Json::Value::boolean(modifier.has_operand));
        if (modifier.has_operand) entry.set("operand", meshToJson(modifier.operand));
        arr.push(entry);
    }
    return arr;
}

bool stackFromJson(const Json::Value& value, MeshKernel::ModifierStack& stack,
                   std::string& error) {
    stack.modifiers.clear();
    if (value.isNull()) return true;
    if (!value.isArray()) {
        error = "modifiers must be an array";
        return false;
    }
    for (const Json::Value& item : value.asArray()) {
        if (!item.isObject()) {
            error = "modifier entry must be an object";
            return false;
        }
        MeshKernel::Modifier modifier;
        if (const Json::Value* name = item.find("name"); name && name->isString()) {
            modifier.name = name->asString();
        }
        if (const Json::Value* type = item.find("type"); type && type->isString()) {
            modifier.type = type->asString();
        }
        if (const Json::Value* enabled = item.find("enabled"); enabled && enabled->isBool()) {
            modifier.enabled = enabled->asBool();
        }
        if (const Json::Value* params = item.find("params"); params && params->isObject()) {
            modifier.params = *params;
        }
        if (const Json::Value* hasOperand = item.find("has_operand");
            hasOperand && hasOperand->isBool()) {
            modifier.has_operand = hasOperand->asBool();
        }
        if (const Json::Value* operand = item.find("operand");
            operand && modifier.has_operand) {
            std::string meshError;
            if (!meshFromJson(*operand, modifier.operand, meshError)) {
                error = meshError;
                return false;
            }
        }
        stack.modifiers.push_back(std::move(modifier));
    }
    return true;
}

}  // namespace

Json::Value materialToJson(const MeshKernel::Material& material) {
    Json::Value obj = Json::Value::object();
    obj.set("alpha", Json::Value::number(material.alpha));
    obj.set("base_color", vec3ToJson(material.base_color));
    obj.set("emissive", vec3ToJson(material.emissive));
    obj.set("metallic", Json::Value::number(material.metallic));
    obj.set("name", Json::Value::string(material.name));
    obj.set("roughness", Json::Value::number(material.roughness));
    return obj;
}

bool materialFromJson(const Json::Value& value, MeshKernel::Material& material) {
    if (!value.isObject()) return false;
    if (const Json::Value* name = value.find("name"); name && name->isString()) {
        material.name = name->asString();
    }
    material.base_color = readVec3(value, "base_color", material.base_color);
    material.emissive = readVec3(value, "emissive", material.emissive);
    readNumber(value, "metallic", material.metallic);
    readNumber(value, "roughness", material.roughness);
    readNumber(value, "alpha", material.alpha);
    return true;
}

Json::Value meshToJson(const MeshKernel::Mesh& mesh) {
    Json::Value obj = Json::Value::object();
    Json::Value positions = Json::Value::array();
    for (const Vec3& p : mesh.positions) positions.push(vec3ToJson(p));
    obj.set("positions", positions);
    Json::Value faces = Json::Value::array();
    for (const auto& face : mesh.faces) {
        Json::Value entry = Json::Value::object();
        Json::Value verts = Json::Value::array();
        for (int v : face.vertices) verts.push(Json::Value::number(static_cast<double>(v)));
        Json::Value uvs = Json::Value::array();
        for (const Vec2& uv : face.uvs) uvs.push(vec2ToJson(uv));
        entry.set("vertices", verts);
        entry.set("uvs", uvs);
        entry.set("material_slot", Json::Value::number(static_cast<double>(face.material_slot)));
        entry.set("smooth", Json::Value::boolean(face.smooth));
        faces.push(entry);
    }
    obj.set("faces", faces);
    Json::Value materials = Json::Value::array();
    for (const auto& material : mesh.materials) materials.push(materialToJson(material));
    obj.set("materials", materials);
    Json::Value seams = Json::Value::array();
    for (const auto& seam : mesh.seams) {
        Json::Value entry = Json::Value::array();
        entry.push(Json::Value::number(static_cast<double>(seam.first)));
        entry.push(Json::Value::number(static_cast<double>(seam.second)));
        seams.push(entry);
    }
    obj.set("seams", seams);
    return obj;
}

bool meshFromJson(const Json::Value& value, MeshKernel::Mesh& mesh, std::string& error) {
    if (!value.isObject()) {
        error = "mesh must be an object";
        return false;
    }
    MeshKernel::Mesh parsed;
    const Json::Value* positions = value.find("positions");
    if (positions == nullptr || !positions->isArray()) {
        error = "mesh positions missing";
        return false;
    }
    for (const Json::Value& p : positions->asArray()) {
        if (!p.isArray() || p.size() < 3 || !p[0].isNumber() || !p[1].isNumber() ||
            !p[2].isNumber()) {
            error = "invalid mesh position";
            return false;
        }
        parsed.positions.push_back({p[0].asNumber(), p[1].asNumber(), p[2].asNumber()});
    }
    const Json::Value* faces = value.find("faces");
    if (faces == nullptr || !faces->isArray()) {
        error = "mesh faces missing";
        return false;
    }
    for (const Json::Value& f : faces->asArray()) {
        if (!f.isObject()) {
            error = "invalid mesh face";
            return false;
        }
        MeshKernel::Face face;
        const Json::Value* verts = f.find("vertices");
        if (verts == nullptr || !verts->isArray()) {
            error = "face vertices missing";
            return false;
        }
        for (const Json::Value& v : verts->asArray()) {
            if (!v.isNumber()) {
                error = "invalid face vertex";
                return false;
            }
            const int index = static_cast<int>(std::llround(v.asNumber()));
            if (index < 0 || static_cast<std::size_t>(index) >= parsed.positions.size()) {
                error = "face vertex out of range";
                return false;
            }
            face.vertices.push_back(index);
        }
        if (const Json::Value* uvs = f.find("uvs"); uvs && uvs->isArray()) {
            for (const Json::Value& uv : uvs->asArray()) {
                if (!uv.isArray() || uv.size() < 2 || !uv[0].isNumber() ||
                    !uv[1].isNumber()) {
                    error = "invalid face uv";
                    return false;
                }
                face.uvs.push_back({uv[0].asNumber(), uv[1].asNumber()});
            }
        }
        if (const Json::Value* slot = f.find("material_slot"); slot && slot->isNumber()) {
            face.material_slot = static_cast<int>(std::llround(slot->asNumber()));
        }
        if (const Json::Value* smooth = f.find("smooth"); smooth && smooth->isBool()) {
            face.smooth = smooth->asBool();
        }
        parsed.faces.push_back(std::move(face));
    }
    if (const Json::Value* materials = value.find("materials"); materials && materials->isArray()) {
        for (const Json::Value& m : materials->asArray()) {
            MeshKernel::Material material;
            if (!materialFromJson(m, material)) {
                error = "invalid mesh material";
                return false;
            }
            parsed.materials.push_back(std::move(material));
        }
    }
    if (const Json::Value* seams = value.find("seams"); seams && seams->isArray()) {
        for (const Json::Value& seam : seams->asArray()) {
            if (!seam.isArray() || seam.size() < 2 || !seam[0].isNumber() ||
                !seam[1].isNumber()) {
                error = "invalid seam";
                return false;
            }
            int a = static_cast<int>(std::llround(seam[0].asNumber()));
            int b = static_cast<int>(std::llround(seam[1].asNumber()));
            if (a > b) std::swap(a, b);
            parsed.seams.insert({a, b});
        }
    }
    mesh = std::move(parsed);
    return true;
}

Json::Value Document::toJson() const {
    Json::Value root = Json::Value::object();
    Json::Value objs = Json::Value::object();
    for (const auto& [name, object] : objects) {
        Json::Value entry = Json::Value::object();
        entry.set("name", Json::Value::string(object.name));
        entry.set("mesh", meshToJson(object.mesh));
        entry.set("modifiers", stackToJson(object.modifiers));
        entry.set("parent", Json::Value::string(object.parent));
        entry.set("visible", Json::Value::boolean(object.visible));
        entry.set("collection", Json::Value::string(object.collection));
        Json::Value tags = Json::Value::array();
        for (const std::string& tag : object.tags) tags.push(Json::Value::string(tag));
        entry.set("tags", tags);
        entry.set("pivot", vec3ToJson(object.pivot));
        Json::Value sockets = Json::Value::object();
        for (const auto& [socketName, pos] : object.sockets) {
            sockets.set(socketName, vec3ToJson(pos));
        }
        entry.set("sockets", sockets);
        entry.set("lod_level", Json::Value::number(static_cast<double>(object.lod_level)));
        entry.set("collision", Json::Value::boolean(object.collision));
        entry.set("collision_source", Json::Value::string(object.collision_source));
        objs.set(name, entry);
    }
    root.set("objects", objs);
    Json::Value mats = Json::Value::object();
    for (const auto& [name, material] : materials) {
        mats.set(name, materialToJson(material));
    }
    root.set("materials", mats);
    Json::Value cols = Json::Value::object();
    for (const auto& [name, members] : collections) {
        Json::Value arr = Json::Value::array();
        for (const std::string& member : members) arr.push(Json::Value::string(member));
        cols.set(name, arr);
    }
    root.set("collections", cols);
    root.set("unit_scale", Json::Value::number(unit_scale));
    root.set("unit", Json::Value::string(unit));
    root.set("profile", Json::Value::string(profile));
    root.set("overrides", overrides);
    root.set("version", Json::Value::number(1));
    return root;
}

bool Document::fromJson(const Json::Value& value, Document& out, std::string& error) {
    if (!value.isObject()) {
        error = "document must be an object";
        return false;
    }
    if (const Json::Value* version = value.find("version");
        version && version->isNumber() && std::llround(version->asNumber()) != 1) {
        error = "unsupported hypr3d document version";
        return false;
    }
    Document parsed;
    if (const Json::Value* unitScale = value.find("unit_scale");
        unitScale && unitScale->isNumber()) {
        parsed.unit_scale = unitScale->asNumber();
    }
    if (const Json::Value* unit = value.find("unit"); unit && unit->isString()) {
        parsed.unit = unit->asString();
    }
    if (const Json::Value* profile = value.find("profile"); profile && profile->isString()) {
        parsed.profile = profile->asString();
    }
    if (const Json::Value* overrides = value.find("overrides"); overrides && overrides->isObject()) {
        parsed.overrides = *overrides;
    }
    if (const Json::Value* mats = value.find("materials"); mats && mats->isObject()) {
        for (const auto& [name, m] : mats->asObject()) {
            MeshKernel::Material material;
            if (!materialFromJson(m, material)) {
                error = "invalid material '" + name + "'";
                return false;
            }
            parsed.materials[name] = material;
        }
    }
    if (const Json::Value* cols = value.find("collections"); cols && cols->isObject()) {
        for (const auto& [name, members] : cols->asObject()) {
            if (!members.isArray()) {
                error = "invalid collection '" + name + "'";
                return false;
            }
            std::set<std::string> set;
            for (const Json::Value& member : members.asArray()) {
                if (member.isString()) set.insert(member.asString());
            }
            parsed.collections[name] = std::move(set);
        }
    }
    if (const Json::Value* objs = value.find("objects"); objs && objs->isObject()) {
        for (const auto& [name, entry] : objs->asObject()) {
            if (!entry.isObject()) {
                error = "invalid object '" + name + "'";
                return false;
            }
            SceneObject object;
            object.name = name;
            if (const Json::Value* leftName = entry.find("name");
                leftName && leftName->isString()) {
                object.name = leftName->asString();
            }
            if (const Json::Value* mesh = entry.find("mesh")) {
                std::string meshError;
                if (!meshFromJson(*mesh, object.mesh, meshError)) {
                    error = "object '" + name + "': " + meshError;
                    return false;
                }
            }
            if (const Json::Value* mods = entry.find("modifiers")) {
                std::string modError;
                if (!stackFromJson(*mods, object.modifiers, modError)) {
                    error = "object '" + name + "': " + modError;
                    return false;
                }
            }
            if (const Json::Value* parent = entry.find("parent"); parent && parent->isString()) {
                object.parent = parent->asString();
            }
            if (const Json::Value* visible = entry.find("visible"); visible && visible->isBool()) {
                object.visible = visible->asBool();
            }
            if (const Json::Value* collection = entry.find("collection");
                collection && collection->isString()) {
                object.collection = collection->asString();
            }
            if (const Json::Value* tags = entry.find("tags"); tags && tags->isArray()) {
                for (const Json::Value& tag : tags->asArray()) {
                    if (tag.isString()) object.tags.insert(tag.asString());
                }
            }
            object.pivot = readVec3(entry, "pivot");
            if (const Json::Value* sockets = entry.find("sockets"); sockets && sockets->isObject()) {
                for (const auto& [socketName, pos] : sockets->asObject()) {
                    object.sockets[socketName] = {
                        pos.isArray() && pos.size() > 0 && pos[0].isNumber() ? pos[0].asNumber() : 0.0,
                        pos.isArray() && pos.size() > 1 && pos[1].isNumber() ? pos[1].asNumber() : 0.0,
                        pos.isArray() && pos.size() > 2 && pos[2].isNumber() ? pos[2].asNumber() : 0.0};
                }
            }
            if (const Json::Value* lod = entry.find("lod_level"); lod && lod->isNumber()) {
                object.lod_level = static_cast<int>(std::llround(lod->asNumber()));
            }
            if (const Json::Value* collision = entry.find("collision");
                collision && collision->isBool()) {
                object.collision = collision->asBool();
            }
            if (const Json::Value* source = entry.find("collision_source");
                source && source->isString()) {
                object.collision_source = source->asString();
            }
            parsed.objects[name] = std::move(object);
        }
    }
    // Rebuild children links deterministically from parent fields.
    for (auto& [name, object] : parsed.objects) {
        object.children.clear();
        (void)name;
    }
    for (const auto& [name, object] : parsed.objects) {
        if (!object.parent.empty() && parsed.objects.count(object.parent) != 0) {
            parsed.objects[object.parent].children.insert(name);
        }
    }
    out = std::move(parsed);
    return true;
}

std::string canonicalDump(const Json::Value& value) {
    switch (value.type()) {
        case Json::Value::Type::Null: return "null";
        case Json::Value::Type::Bool: return value.asBool() ? "true" : "false";
        case Json::Value::Type::Number: {
            double number = value.asNumber();
            if (std::fabs(number) < 0.0000005) number = 0.0;
            char buffer[64];
            std::snprintf(buffer, sizeof(buffer), "%.6f", number);
            return std::string(buffer);
        }
        case Json::Value::Type::String: {
            Json::Value copy = Json::Value::string(value.asString());
            return copy.dump();
        }
        case Json::Value::Type::Array: {
            std::string out = "[";
            bool first = true;
            for (const Json::Value& item : value.asArray()) {
                if (!first) out += ",";
                first = false;
                out += canonicalDump(item);
            }
            out += "]";
            return out;
        }
        case Json::Value::Type::Object: {
            std::string out = "{";
            bool first = true;
            for (const auto& [key, item] : value.asObject()) {
                if (!first) out += ",";
                first = false;
                Json::Value keyValue = Json::Value::string(key);
                out += keyValue.dump();
                out += ":";
                out += canonicalDump(item);
            }
            out += "}";
            return out;
        }
    }
    return "null";
}

std::string Document::canonicalString() const { return canonicalDump(toJson()); }
std::string Document::stateHash() const { return fnv1a64Hex(canonicalString()); }

bool validResourceName(const std::string& name) {
    if (name.empty() || name.size() > 128) return false;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        const bool digit = c >= '0' && c <= '9';
        if (i == 0 && !letter) return false;
        if (!(letter || digit || c == '-' || c == '.')) return false;
    }
    return true;
}

bool documentHasCycle(const Document& doc) {
    for (const auto& [name, object] : doc.objects) {
        std::set<std::string> seen;
        std::string current = name;
        while (!current.empty()) {
            if (!seen.insert(current).second) return true;
            auto found = doc.objects.find(current);
            if (found == doc.objects.end()) break;
            current = found->second.parent;
        }
    }
    return false;
}

MeshKernel::Mesh evaluatedMesh(const SceneObject& object, std::string* error) {
    MeshKernel::Mesh result;
    if (!MeshKernel::applyModifiers(object.mesh, object.modifiers, result, error)) {
        return object.mesh;
    }
    return result;
}

Json::Value objectSummary(const SceneObject& object) {
    const MeshKernel::Mesh mesh = evaluatedMesh(object);
    Json::Value entry = Json::Value::object();
    entry.set("name", Json::Value::string(object.name));
    entry.set("visible", Json::Value::boolean(object.visible));
    entry.set("parent", Json::Value::string(object.parent));
    entry.set("collection", Json::Value::string(object.collection));
    entry.set("modifiers", Json::Value::number(static_cast<double>(object.modifiers.modifiers.size())));
    entry.set("collision", Json::Value::boolean(object.collision));
    entry.set("lod_level", Json::Value::number(static_cast<double>(object.lod_level)));
    const auto stats = MeshKernel::computeStats(mesh);
    entry.set("faces", Json::Value::number(static_cast<double>(stats.faces)));
    entry.set("triangles", Json::Value::number(static_cast<double>(stats.triangles)));
    entry.set("vertices", Json::Value::number(static_cast<double>(stats.vertices)));
    Vec3 min{1e300, 1e300, 1e300};
    Vec3 max{-1e300, -1e300, -1e300};
    for (const Vec3& p : mesh.positions) {
        min.x = std::min(min.x, p.x);
        min.y = std::min(min.y, p.y);
        min.z = std::min(min.z, p.z);
        max.x = std::max(max.x, p.x);
        max.y = std::max(max.y, p.y);
        max.z = std::max(max.z, p.z);
    }
    if (mesh.positions.empty()) min = max = {};
    Json::Value bbox = Json::Value::array();
    bbox.push(vec3ToJson(min));
    bbox.push(vec3ToJson(max));
    entry.set("bbox", bbox);
    Json::Value dims = Json::Value::array();
    dims.push(Json::Value::number(max.x - min.x));
    dims.push(Json::Value::number(max.y - min.y));
    dims.push(Json::Value::number(max.z - min.z));
    entry.set("dimensions", dims);
    return entry;
}

Json::Value documentStats(const Document& doc) {
    std::size_t triangles = 0;
    std::size_t vertices = 0;
    for (const auto& [name, object] : doc.objects) {
        (void)name;
        const MeshKernel::Mesh mesh = evaluatedMesh(object);
        const auto stats = MeshKernel::computeStats(mesh);
        triangles += stats.triangles;
        vertices += stats.vertices;
    }
    Json::Value stats = Json::Value::object();
    stats.set("objects", Json::Value::number(static_cast<double>(doc.objects.size())));
    stats.set("triangles", Json::Value::number(static_cast<double>(triangles)));
    stats.set("vertices", Json::Value::number(static_cast<double>(vertices)));
    stats.set("state_hash", Json::Value::string(doc.stateHash()));
    return stats;
}

ProfileThresholds profileThresholds(const std::string& profile, const Json::Value& overrides) {
    ProfileThresholds result;
    if (profile == "vehicle") {
        result = {60000, 40000, true, 0.01};
    } else if (profile == "building") {
        result = {100000, 60000, true, 0.02};
    } else if (profile == "kit") {
        result = {15000, 10000, false, 0.01};
    } else if (profile == "cad") {
        // CAD mode: solid-model checks instead of game-asset conventions.
        result = {200000, 200000, false, 0.0, false, false, false, true, true};
    } else {
        result = {5000, 3000, false, 0.01};
    }
    if (!overrides.isObject()) return result;
    double number = 0.0;
    if (readNumber(overrides, "max_triangles", number)) {
        result.max_triangles = static_cast<int>(std::llround(number));
    }
    if (readNumber(overrides, "max_vertices", number)) {
        result.max_vertices = static_cast<int>(std::llround(number));
    }
    if (readNumber(overrides, "ground_tolerance", number)) {
        result.ground_tolerance = number;
    }
    const auto boolOverride = [&](const char* key, bool& target) {
        if (const Json::Value* value = overrides.find(key); value && value->isBool()) {
            target = value->asBool();
        }
    };
    boolOverride("require_collision", result.require_collision);
    boolOverride("require_uv", result.require_uv);
    boolOverride("require_material", result.require_material);
    boolOverride("require_grounded", result.require_grounded);
    boolOverride("watertight", result.watertight);
    boolOverride("strict", result.strict);
    if (result.strict) result.watertight = true;
    return result;
}

}  // namespace hypr3d
