#pragma once

#include "hypr3d/json.hpp"
#include "hypr3d/mesh.hpp"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace hypr3d {

struct Socket {
    std::string name;
    Vec3 position{};
};

struct SceneObject {
    std::string name;
    MeshKernel::Mesh mesh;
    MeshKernel::ModifierStack modifiers;
    std::string parent;
    std::set<std::string> children;
    bool visible = true;
    std::string collection;
    std::set<std::string> tags;
    Vec3 pivot{};
    std::map<std::string, Vec3> sockets;
    int lod_level = 0;
    bool collision = false;
    std::string collision_source;
};

struct ProfileThresholds {
    int max_triangles = 5000;
    int max_vertices = 3000;
    bool require_collision = false;
    double ground_tolerance = 0.01;
    bool require_uv = true;
    bool require_material = true;
    bool require_grounded = true;
    bool watertight = false;
    bool strict = false;
};

struct Document {
    std::map<std::string, SceneObject> objects;
    std::map<std::string, MeshKernel::Material> materials;
    std::map<std::string, std::set<std::string>> collections;
    double unit_scale = 1.0;
    std::string unit = "m";
    std::string profile = "prop";
    Json::Value overrides = Json::Value::object();

    Json::Value toJson() const;
    static bool fromJson(const Json::Value& value, Document& out, std::string& error);
    std::string canonicalString() const;
    std::string stateHash() const;
};

ProfileThresholds profileThresholds(const std::string& profile,
                                    const Json::Value& overrides = Json::Value::object());
bool validResourceName(const std::string& name);
bool documentHasCycle(const Document& doc);
MeshKernel::Mesh evaluatedMesh(const SceneObject& object, std::string* error = nullptr);
Json::Value objectSummary(const SceneObject& object);
Json::Value documentStats(const Document& doc);
Json::Value meshToJson(const MeshKernel::Mesh& mesh);
bool meshFromJson(const Json::Value& value, MeshKernel::Mesh& mesh, std::string& error);
Json::Value materialToJson(const MeshKernel::Material& material);
bool materialFromJson(const Json::Value& value, MeshKernel::Material& material);
std::string canonicalDump(const Json::Value& value);

}  // namespace hypr3d
