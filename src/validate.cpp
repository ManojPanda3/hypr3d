#include "hypr3d/validate.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>

#include "hypr3d/util.hpp"

namespace hypr3d {

namespace {

Json::Value mergeObjects(const Json::Value& base, const Json::Value& extra) {
    Json::Value result = base.isObject() ? base : Json::Value::object();
    if (!extra.isObject()) return result;
    for (const auto& [key, value] : extra.asObject()) result.set(key, value);
    return result;
}

std::pair<Vec3, Vec3> meshBounds(const MeshKernel::Mesh& mesh) {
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
    return {min, max};
}

double signedVolume(const MeshKernel::Mesh& mesh) {
    double volume = 0.0;
    for (const auto& face : mesh.faces) {
        if (face.vertices.size() < 3) continue;
        const Vec3& p0 = mesh.positions[static_cast<std::size_t>(face.vertices[0])];
        for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i) {
            const Vec3& p1 = mesh.positions[static_cast<std::size_t>(face.vertices[i])];
            const Vec3& p2 = mesh.positions[static_cast<std::size_t>(face.vertices[i + 1])];
            volume += p0.dot(p1.cross(p2)) / 6.0;
        }
    }
    return volume;
}

bool hasInconsistentWinding(const MeshKernel::Mesh& mesh) {
    // A consistently oriented manifold uses each undirected edge in opposite
    // directions by its two incident faces.
    struct EdgeUse {
        int forward = 0;
        int backward = 0;
    };
    std::map<std::pair<int, int>, EdgeUse> directed;
    for (const auto& face : mesh.faces) {
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            const int a = face.vertices[i];
            const int b = face.vertices[(i + 1) % face.vertices.size()];
            if (a == b) continue;
            const auto key = a < b ? std::make_pair(a, b) : std::make_pair(b, a);
            if (a < b) ++directed[key].forward;
            else ++directed[key].backward;
        }
    }
    for (const auto& [edge, use] : directed) {
        (void)edge;
        const int total = use.forward + use.backward;
        if (total < 2) continue;
        if (use.forward == 0 || use.backward == 0) return true;
        if (total > 2 && use.forward != use.backward) return true;
    }
    return false;
}

}  // namespace

const char* severityName(Severity severity) {
    switch (severity) {
        case Severity::Error: return "error";
        case Severity::Warning: return "warning";
        case Severity::Info: return "info";
    }
    return "error";
}

Json::Value findingToJson(const Finding& finding) {
    Json::Value entry = Json::Value::object();
    entry.set("entity", Json::Value::string(finding.entity));
    entry.set("rule", Json::Value::string(finding.rule));
    entry.set("severity", Json::Value::string(severityName(finding.severity)));
    if (finding.has_measured) entry.set("measured", Json::Value::number(finding.measured));
    if (finding.has_threshold) entry.set("threshold", Json::Value::number(finding.threshold));
    if (!finding.hint.empty()) entry.set("hint", Json::Value::string(finding.hint));
    return entry;
}

Json::Value findingsToJson(const std::vector<Finding>& findings) {
    Json::Value arr = Json::Value::array();
    for (const Finding& finding : findings) arr.push(findingToJson(finding));
    return arr;
}

std::vector<Finding> validateDocument(const Document& doc, const std::string& profile,
                                      const Json::Value& callOverrides) {
    std::vector<Finding> findings;
    const std::string effectiveProfile = profile.empty() ? doc.profile : profile;
    const Json::Value merged = mergeObjects(doc.overrides, callOverrides);
    const ProfileThresholds limits = profileThresholds(effectiveProfile, merged);
    auto add = [&](Finding finding) { findings.push_back(std::move(finding)); };

    if (doc.objects.empty()) {
        Finding f;
        f.entity = "scene";
        f.rule = "empty_object";
        f.severity = Severity::Warning;
        f.hint = "scene contains no objects";
        add(f);
    }
    if (documentHasCycle(doc)) {
        Finding f;
        f.entity = "scene";
        f.rule = "hierarchy_cycle";
        f.severity = Severity::Error;
        f.hint = "parent hierarchy contains a cycle";
        add(f);
    }
    bool hasAnyCollision = false;
    for (const auto& [name, object] : doc.objects) {
        (void)name;
        if (object.collision) hasAnyCollision = true;
    }
    for (const auto& [name, object] : doc.objects) {
        const MeshKernel::Mesh mesh = evaluatedMesh(object);
        if (!validResourceName(name)) {
            Finding f;
            f.entity = name;
            f.rule = "bad_name";
            f.severity = Severity::Warning;
            f.hint = "object names should start with a letter/_ and contain letters, digits, _ - .";
            add(f);
        }
        if (object.collision) continue;
        if (mesh.faces.empty() || mesh.positions.empty()) {
            Finding f;
            f.entity = name;
            f.rule = "empty_object";
            f.severity = Severity::Warning;
            f.hint = "object has no faces or vertices";
            add(f);
            continue;
        }
        std::size_t nanCount = 0;
        for (const Vec3& p : mesh.positions) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) ++nanCount;
        }
        if (nanCount > 0) {
            Finding f;
            f.entity = name;
            f.rule = "nan_vertex";
            f.severity = Severity::Error;
            f.has_measured = true;
            f.measured = static_cast<double>(nanCount);
            f.hint = "replace non-finite vertex coordinates";
            add(f);
        }
        std::size_t degenerate = 0;
        std::size_t missingUv = 0;
        std::size_t missingMaterial = 0;
        for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
            const auto& face = mesh.faces[fi];
            if (MeshKernel::faceArea(mesh, static_cast<int>(fi)) <= 1e-10) ++degenerate;
            if (face.uvs.size() != face.vertices.size() || face.uvs.empty()) ++missingUv;
            if (face.material_slot < 0 ||
                static_cast<std::size_t>(face.material_slot) >= mesh.materials.size() ||
                mesh.materials[static_cast<std::size_t>(face.material_slot)].name.empty() ||
                mesh.materials[static_cast<std::size_t>(face.material_slot)].name == "default") {
                ++missingMaterial;
            }
        }
        if (mesh.materials.empty()) missingMaterial = mesh.faces.size();
        if (degenerate > 0) {
            Finding f;
            f.entity = name;
            f.rule = "degenerate_face";
            f.severity = Severity::Error;
            f.has_measured = true;
            f.measured = static_cast<double>(degenerate);
            f.hint = "remove zero-area faces";
            add(f);
        }
        const auto stats = MeshKernel::computeStats(mesh);
        if (stats.boundary_edges > 0) {
            Finding f;
            f.entity = name;
            f.rule = "boundary_edge";
            f.severity = limits.watertight ? Severity::Error : Severity::Warning;
            f.has_measured = true;
            f.measured = static_cast<double>(stats.boundary_edges);
            f.hint = limits.watertight
                         ? "CAD mode requires closed watertight solids; cap open edges"
                         : "open edges are allowed for game assets but may indicate holes";
            add(f);
        }
        if (stats.non_manifold_edges > 0) {
            Finding f;
            f.entity = name;
            f.rule = "non_manifold_edge";
            f.severity = (limits.watertight && limits.strict) ? Severity::Error
                                                              : Severity::Warning;
            f.has_measured = true;
            f.measured = static_cast<double>(stats.non_manifold_edges);
            f.hint = "edge shared by more than two faces";
            add(f);
        }
        bool flipped = false;
        if (stats.closed && stats.non_manifold_edges == 0) {
            flipped = signedVolume(mesh) < -1e-9;
        } else {
            flipped = hasInconsistentWinding(mesh);
        }
        if (flipped) {
            Finding f;
            f.entity = name;
            f.rule = "flipped_winding";
            f.severity = Severity::Error;
            f.hint = "recalculate or flip face winding";
            add(f);
        }
        if (missingUv > 0 && limits.require_uv) {
            Finding f;
            f.entity = name;
            f.rule = "missing_uv";
            f.severity = Severity::Error;
            f.has_measured = true;
            f.measured = static_cast<double>(missingUv);
            f.hint = "run a planar or box UV projection";
            add(f);
        }
        if (missingMaterial > 0 && limits.require_material) {
            Finding f;
            f.entity = name;
            f.rule = "missing_material";
            f.severity = Severity::Error;
            f.has_measured = true;
            f.measured = static_cast<double>(missingMaterial);
            f.hint = "assign a material slot to every face";
            add(f);
        }
        const auto [min, max] = meshBounds(mesh);
        (void)max;
        if (!mesh.positions.empty()) {
            const double minZ = min.z;
            if (limits.require_grounded && std::fabs(minZ) > limits.ground_tolerance &&
                object.tags.count("intent:seated") == 0) {
                Finding f;
                f.entity = name;
                f.rule = "ungrounded";
                f.severity = Severity::Error;
                f.has_measured = true;
                f.measured = minZ;
                f.has_threshold = true;
                f.threshold = limits.ground_tolerance;
                f.hint = "place the object so its minimum Z is on the ground (z=0)";
                add(f);
            }
        }
        if (static_cast<int>(stats.triangles) > limits.max_triangles) {
            Finding f;
            f.entity = name;
            f.rule = "triangle_budget";
            f.severity = Severity::Error;
            f.has_measured = true;
            f.measured = static_cast<double>(stats.triangles);
            f.has_threshold = true;
            f.threshold = static_cast<double>(limits.max_triangles);
            f.hint = "reduce triangles with decimate/LOD or raise the profile budget";
            add(f);
        }
        if (static_cast<int>(stats.vertices) > limits.max_vertices) {
            Finding f;
            f.entity = name;
            f.rule = "vertex_budget";
            f.severity = Severity::Error;
            f.has_measured = true;
            f.measured = static_cast<double>(stats.vertices);
            f.has_threshold = true;
            f.threshold = static_cast<double>(limits.max_vertices);
            f.hint = "reduce vertices with decimate/LOD or raise the profile budget";
            add(f);
        }
        if (limits.require_collision) {
            bool satisfied = false;
            for (const auto& [otherName, other] : doc.objects) {
                (void)otherName;
                if (other.collision &&
                    (other.collision_source == name ||
                     (other.collision_source.empty() && hasAnyCollision))) {
                    satisfied = true;
                    break;
                }
            }
            if (!satisfied) {
                Finding f;
                f.entity = name;
                f.rule = "missing_collision";
                f.severity = Severity::Error;
                f.has_measured = true;
                f.measured = 0.0;
                f.has_threshold = true;
                f.threshold = 1.0;
                f.hint = "add collision(" + name + ", type=\"box\"|\"convex\"|\"mesh\")";
                add(f);
            }
        }
    }
    std::sort(findings.begin(), findings.end(),
              [](const Finding& a, const Finding& b) {
                  if (a.entity != b.entity) return a.entity < b.entity;
                  return a.rule < b.rule;
              });
    return findings;
}

}  // namespace hypr3d
