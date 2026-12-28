#include "hypr3d/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>
#include <queue>
#include <string>

namespace hypr3d::MeshKernel {

namespace {

Edge canonicalEdge(int a, int b) { return a < b ? Edge{a, b} : Edge{b, a}; }

void ensureDefaultMaterial(Mesh& mesh) {
    if (mesh.materials.empty()) {
        mesh.materials.push_back(Material{});
        mesh.materials[0].name = "default";
    }
}

int addVertex(Mesh& mesh, const Vec3& p) {
    mesh.positions.push_back(p);
    return static_cast<int>(mesh.positions.size()) - 1;
}

void addFace(Mesh& mesh, std::vector<int> vertices, std::vector<Vec2> uvs,
             int material = 0, bool smooth = false) {
    Face face;
    face.vertices = std::move(vertices);
    face.uvs = std::move(uvs);
    face.material_slot = material;
    face.smooth = smooth;
    mesh.faces.push_back(std::move(face));
}

void addQuad(Mesh& mesh, int a, int b, int c, int d, int material = 0) {
    addFace(mesh, {a, b, c, d},
            {{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}}, material);
}

double axisComponent(const Vec3& v, char axis) {
    if (axis == 'x' || axis == 'X') return v.x;
    if (axis == 'y' || axis == 'Y') return v.y;
    return v.z;
}

char normalizeAxis(char axis) {
    if (axis == 'X') return 'x';
    if (axis == 'Y') return 'y';
    if (axis == 'Z') return 'z';
    return axis;
}

bool validFace(const Mesh& mesh, int index) {
    return index >= 0 && static_cast<std::size_t>(index) < mesh.faces.size();
}

void reverseFace(Face& face) {
    std::reverse(face.vertices.begin(), face.vertices.end());
    std::reverse(face.uvs.begin(), face.uvs.end());
}

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
}

std::vector<int> triangulateFaceIndices(const Face& face) {
    std::vector<int> result;
    if (face.vertices.size() < 3) return result;
    result.reserve((face.vertices.size() - 2) * 3);
    for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i) {
        result.push_back(face.vertices[0]);
        result.push_back(face.vertices[i]);
        result.push_back(face.vertices[i + 1]);
    }
    return result;
}

Vec3 computeNewellNormal(const Mesh& mesh, const Face& face) {
    Vec3 normal{};
    const std::size_t n = face.vertices.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3& current =
            mesh.positions[static_cast<std::size_t>(face.vertices[i])];
        const Vec3& next =
            mesh.positions[static_cast<std::size_t>(face.vertices[(i + 1) % n])];
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }
    return normal;
}

std::map<Edge, std::vector<int>> buildEdgeFaces(const Mesh& mesh) {
    std::map<Edge, std::vector<int>> result;
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        const Face& face = mesh.faces[fi];
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            const int a = face.vertices[i];
            const int b = face.vertices[(i + 1) % face.vertices.size()];
            result[canonicalEdge(a, b)].push_back(static_cast<int>(fi));
        }
    }
    return result;
}

Mesh extractFaces(const Mesh& mesh, const std::vector<int>& faceIndices) {
    Mesh out;
    out.materials = mesh.materials;
    ensureDefaultMaterial(out);
    std::map<int, int> vertexMap;
    for (int fi : faceIndices) {
        const Face& face = mesh.faces[static_cast<std::size_t>(fi)];
        Face copy = face;
        for (int& vi : copy.vertices) {
            auto found = vertexMap.find(vi);
            if (found == vertexMap.end()) {
                const int ni = addVertex(out, mesh.positions[static_cast<std::size_t>(vi)]);
                vertexMap[vi] = ni;
                vi = ni;
            } else {
                vi = found->second;
            }
        }
        out.faces.push_back(std::move(copy));
    }
    return out;
}

}  // namespace

Vec3 parseColorHex(const std::string& hex, bool* ok) {
    if (ok != nullptr) *ok = false;
    if (hex.empty()) return {0.0, 0.0, 0.0};
    std::string text = hex.front() == '#' ? hex.substr(1) : hex;
    auto hexDigit = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    if (text.size() == 3 || text.size() == 4) {
        std::string expanded;
        for (char c : text) {
            expanded.push_back(c);
            expanded.push_back(c);
        }
        text = expanded;
    }
    if (text.size() != 6 && text.size() != 8) return {0.0, 0.0, 0.0};
    int channels[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i) {
        const int hi = hexDigit(text[static_cast<std::size_t>(i * 2)]);
        const int lo = hexDigit(text[static_cast<std::size_t>(i * 2 + 1)]);
        if (hi < 0 || lo < 0) return {0.0, 0.0, 0.0};
        channels[i] = hi * 16 + lo;
    }
    if (text.size() == 8) {
        for (int i = 6; i < 8; ++i) {
            if (hexDigit(text[static_cast<std::size_t>(i)]) < 0) {
                return {0.0, 0.0, 0.0};
            }
        }
    }
    if (ok != nullptr) *ok = true;
    return {channels[0] / 255.0, channels[1] / 255.0, channels[2] / 255.0};
}

std::string formatColorHex(const Vec3& color) {
    const auto byte = [](double v) {
        const double scaled = clamp01(v) * 255.0;
        return static_cast<int>(std::lround(scaled));
    };
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", byte(color.x),
                  byte(color.y), byte(color.z));
    return std::string(buffer);
}

int addMaterial(Mesh& mesh, const Material& material) {
    ensureDefaultMaterial(mesh);
    for (std::size_t i = 0; i < mesh.materials.size(); ++i) {
        if (mesh.materials[i].name == material.name) {
            mesh.materials[i] = material;
            return static_cast<int>(i);
        }
    }
    mesh.materials.push_back(material);
    return static_cast<int>(mesh.materials.size()) - 1;
}

int findMaterial(const Mesh& mesh, const std::string& name) {
    for (std::size_t i = 0; i < mesh.materials.size(); ++i) {
        if (mesh.materials[i].name == name) return static_cast<int>(i);
    }
    return -1;
}

bool assignMaterial(Mesh& mesh, const std::vector<int>& faces, int slot) {
    if (slot < 0 || static_cast<std::size_t>(slot) >= mesh.materials.size()) {
        return false;
    }
    for (int fi : faces) {
        if (!validFace(mesh, fi)) return false;
    }
    for (int fi : faces) {
        mesh.faces[static_cast<std::size_t>(fi)].material_slot = slot;
    }
    return true;
}

// --- Primitives --------------------------------------------------------------

Mesh makeBox(double width, double depth, double height,
             int segmentsX, int segmentsY, int segmentsZ) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    const double x = width * 0.5;
    const double y = depth * 0.5;
    const double z = height * 0.5;
    addVertex(mesh, {-x, -y, -z});
    addVertex(mesh, {x, -y, -z});
    addVertex(mesh, {x, y, -z});
    addVertex(mesh, {-x, y, -z});
    addVertex(mesh, {-x, -y, z});
    addVertex(mesh, {x, -y, z});
    addVertex(mesh, {x, y, z});
    addVertex(mesh, {-x, y, z});
    addQuad(mesh, 0, 3, 2, 1);
    addQuad(mesh, 4, 5, 6, 7);
    addQuad(mesh, 0, 1, 5, 4);
    addQuad(mesh, 1, 2, 6, 5);
    addQuad(mesh, 2, 3, 7, 6);
    addQuad(mesh, 3, 0, 4, 7);
    const int extra = std::max({segmentsX, segmentsY, segmentsZ}) - 1;
    if (extra > 0) {
        FaceSet all = allFaces(mesh);
        for (int i = 0; i < extra; ++i) subdivideFaces(mesh, all, 1);
    }
    return mesh;
}

Mesh makePlane(double width, double depth, int segmentsX, int segmentsY) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    const int nx = std::max(1, segmentsX);
    const int ny = std::max(1, segmentsY);
    const double x0 = -width * 0.5;
    const double y0 = -depth * 0.5;
    for (int j = 0; j <= ny; ++j) {
        for (int i = 0; i <= nx; ++i) {
            addVertex(mesh, {x0 + width * static_cast<double>(i) / nx,
                             y0 + depth * static_cast<double>(j) / ny, 0.0});
        }
    }
    const auto vertex = [nx](int i, int j) { return j * (nx + 1) + i; };
    for (int j = 0; j < ny; ++j) {
        for (int i = 0; i < nx; ++i) {
            const int a = vertex(i, j);
            const int b = vertex(i + 1, j);
            const int c = vertex(i + 1, j + 1);
            const int d = vertex(i, j + 1);
            const double u0 = static_cast<double>(i) / nx;
            const double u1 = static_cast<double>(i + 1) / nx;
            const double v0 = static_cast<double>(j) / ny;
            const double v1 = static_cast<double>(j + 1) / ny;
            addFace(mesh, {a, b, c, d},
                    {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}});
        }
    }
    return mesh;
}

Mesh makePolygon(int sides, double radius, bool filled) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    const int n = std::max(3, sides);
    for (int i = 0; i < n; ++i) {
        const double angle = 2.0 * PI * static_cast<double>(i) / n;
        addVertex(mesh, {radius * std::cos(angle), radius * std::sin(angle), 0.0});
    }
    if (filled) {
        std::vector<int> verts;
        std::vector<Vec2> uvs;
        for (int i = 0; i < n; ++i) {
            verts.push_back(i);
            uvs.push_back({0.5 + 0.5 * std::cos(2.0 * PI * i / n),
                           0.5 + 0.5 * std::sin(2.0 * PI * i / n)});
        }
        addFace(mesh, verts, uvs);
    }
    return mesh;
}

Mesh makeCylinder(double radius, double height, int sides, bool caps) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    const int n = std::max(3, sides);
    const double z0 = -height * 0.5;
    const double z1 = height * 0.5;
    for (int i = 0; i < n; ++i) {
        const double a = 2.0 * PI * i / n;
        addVertex(mesh, {radius * std::cos(a), radius * std::sin(a), z0});
    }
    for (int i = 0; i < n; ++i) {
        const double a = 2.0 * PI * i / n;
        addVertex(mesh, {radius * std::cos(a), radius * std::sin(a), z1});
    }
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        const double u0 = static_cast<double>(i) / n;
        const double u1 = static_cast<double>(i + 1) / n;
        addFace(mesh, {i, j, n + j, n + i},
                {{u0, 0.0}, {u1, 0.0}, {u1, 1.0}, {u0, 1.0}});
    }
    if (caps) {
        std::vector<int> bottom;
        std::vector<Vec2> bottomUv;
        std::vector<int> top;
        std::vector<Vec2> topUv;
        for (int i = n - 1; i >= 0; --i) {
            const double a = 2.0 * PI * i / n;
            bottom.push_back(i);
            bottomUv.push_back({0.5 + 0.5 * std::cos(a), 0.5 + 0.5 * std::sin(a)});
        }
        for (int i = 0; i < n; ++i) {
            const double a = 2.0 * PI * i / n;
            top.push_back(n + i);
            topUv.push_back({0.5 + 0.5 * std::cos(a), 0.5 + 0.5 * std::sin(a)});
        }
        addFace(mesh, bottom, bottomUv);
        addFace(mesh, top, topUv);
    }
    return mesh;
}

Mesh makeCone(double radius, double height, int sides, bool cap, double topRadius) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    const int n = std::max(3, sides);
    const double z0 = -height * 0.5;
    const double z1 = height * 0.5;
    for (int i = 0; i < n; ++i) {
        const double a = 2.0 * PI * i / n;
        addVertex(mesh, {radius * std::cos(a), radius * std::sin(a), z0});
    }
    if (topRadius > 1e-12) {
        for (int i = 0; i < n; ++i) {
            const double a = 2.0 * PI * i / n;
            addVertex(mesh, {topRadius * std::cos(a), topRadius * std::sin(a), z1});
        }
        for (int i = 0; i < n; ++i) {
            const int j = (i + 1) % n;
            const double u0 = static_cast<double>(i) / n;
            const double u1 = static_cast<double>(i + 1) / n;
            addFace(mesh, {i, j, n + j, n + i},
                    {{u0, 0.0}, {u1, 0.0}, {u1, 1.0}, {u0, 1.0}});
        }
        if (cap) {
            std::vector<int> bottom;
            std::vector<Vec2> bottomUv;
            for (int i = n - 1; i >= 0; --i) {
                const double a = 2.0 * PI * i / n;
                bottom.push_back(i);
                bottomUv.push_back({0.5 + 0.5 * std::cos(a), 0.5 + 0.5 * std::sin(a)});
            }
            addFace(mesh, bottom, bottomUv);
            std::vector<int> top;
            std::vector<Vec2> topUv;
            for (int i = 0; i < n; ++i) {
                const double a = 2.0 * PI * i / n;
                top.push_back(n + i);
                topUv.push_back({0.5 + 0.5 * std::cos(a), 0.5 + 0.5 * std::sin(a)});
            }
            addFace(mesh, top, topUv);
        }
        recalcNormals(mesh);
        return mesh;
    }
    const int apex = addVertex(mesh, {0.0, 0.0, z1});
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        const double u0 = static_cast<double>(i) / n;
        const double u1 = static_cast<double>(i + 1) / n;
        addFace(mesh, {i, j, apex},
                {{u0, 0.0}, {u1, 0.0}, {(u0 + u1) * 0.5, 1.0}});
    }
    if (cap) {
        std::vector<int> bottom;
        std::vector<Vec2> uv;
        for (int i = n - 1; i >= 0; --i) {
            const double a = 2.0 * PI * i / n;
            bottom.push_back(i);
            uv.push_back({0.5 + 0.5 * std::cos(a), 0.5 + 0.5 * std::sin(a)});
        }
        addFace(mesh, bottom, uv);
    }
    return mesh;
}

Mesh makeLoft(const std::vector<std::vector<Vec3>>& rings, bool caps) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    if (rings.size() < 2 || rings[0].size() < 3) return mesh;
    const std::size_t n = rings[0].size();
    for (const auto& ring : rings) {
        if (ring.size() != n) return mesh;
        for (const Vec3& p : ring) addVertex(mesh, p);
    }
    for (std::size_t r = 0; r + 1 < rings.size(); ++r) {
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t j = (i + 1) % n;
            const int a = static_cast<int>(r * n + i);
            const int b = static_cast<int>(r * n + j);
            const int c = static_cast<int>((r + 1) * n + j);
            const int d = static_cast<int>((r + 1) * n + i);
            const double u0 = static_cast<double>(i) / n;
            const double u1 = static_cast<double>(i + 1) / n;
            addFace(mesh, {a, b, c, d},
                    {{u0, 0.0}, {u1, 0.0}, {u1, 1.0}, {u0, 1.0}}, 0, true);
        }
    }
    if (caps) {
        std::vector<int> bottom;
        std::vector<Vec2> bottomUv;
        for (std::size_t i = n; i-- > 0;) {
            bottom.push_back(static_cast<int>(i));
            bottomUv.push_back({0.5, 0.5});
        }
        addFace(mesh, bottom, bottomUv);
        std::vector<int> top;
        std::vector<Vec2> topUv;
        const std::size_t base = (rings.size() - 1) * n;
        for (std::size_t i = 0; i < n; ++i) {
            top.push_back(static_cast<int>(base + i));
            topUv.push_back({0.5, 0.5});
        }
        addFace(mesh, top, topUv);
    }
    recalcNormals(mesh);
    return mesh;
}

Mesh makeRevolve(const std::vector<Vec2>& profile, int segments, double angleDegrees,
                 bool caps, bool close) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    if (profile.size() < 2) return mesh;
    const auto samePoint = [](const Vec2& a, const Vec2& b) {
        return std::hypot(a.x - b.x, a.y - b.y) <= 1e-12;
    };
    std::vector<Vec2> points;
    for (const Vec2& p : profile) {
        if (points.empty() || !samePoint(p, points.back())) points.push_back(p);
    }
    if (points.size() < 2) return mesh;
    bool closed = false;
    if (close) {
        if (samePoint(points.front(), points.back())) {
            points.pop_back();
            closed = points.size() >= 3;
        } else {
            closed = points.front().x > 1e-12 && points.back().x > 1e-12 &&
                     points.size() >= 3;
        }
    } else if (samePoint(points.front(), points.back())) {
        points.pop_back();
    }
    if (points.size() < 2) return mesh;
    const int n = std::max(3, segments);
    const double angle = std::clamp(angleDegrees, 1.0, 360.0);
    const bool full = angle >= 359.999;
    const int columns = full ? n : n + 1;
    const std::size_t m = points.size();
    std::vector<int> axisVertex(m, -1);
    std::vector<int> grid(static_cast<std::size_t>(columns) * m, -1);
    for (int c = 0; c < columns; ++c) {
        const double theta = (angle * PI / 180.0) * static_cast<double>(c) / n;
        const double cs = std::cos(theta), sn = std::sin(theta);
        for (std::size_t p = 0; p < m; ++p) {
            if (points[p].x <= 1e-12) {
                if (axisVertex[p] < 0) {
                    axisVertex[p] = addVertex(mesh, {0.0, 0.0, points[p].y});
                }
                grid[static_cast<std::size_t>(c) * m + p] = axisVertex[p];
            } else {
                grid[static_cast<std::size_t>(c) * m + p] =
                    addVertex(mesh, {points[p].x * cs, points[p].x * sn, points[p].y});
            }
        }
    }
    const auto vertex = [&](int c, std::size_t p) {
        return grid[static_cast<std::size_t>(c) * m + p];
    };
    const std::size_t segmentsProfile = closed ? m : m - 1;
    for (int c = 0; c < n; ++c) {
        const int c0 = c;
        const int c1 = full ? (c + 1) % n : c + 1;
        for (std::size_t p = 0; p < segmentsProfile; ++p) {
            const std::size_t q = (p + 1) % m;
            const bool pAxis = points[p].x <= 1e-12;
            const bool qAxis = points[q].x <= 1e-12;
            if (pAxis && qAxis) continue;
            const int a = vertex(c0, p);
            const int b = vertex(c1, p);
            const int cc = vertex(c1, q);
            const int d = vertex(c0, q);
            const double u0 = static_cast<double>(c) / n;
            const double u1 = static_cast<double>(c + 1) / n;
            const double v0 = static_cast<double>(p) / segmentsProfile;
            const double v1 = static_cast<double>(p + 1) / segmentsProfile;
            if (pAxis) {
                addFace(mesh, {a, cc, d}, {{(u0 + u1) * 0.5, v0}, {u1, v1}, {u0, v1}},
                        0, true);
            } else if (qAxis) {
                addFace(mesh, {a, b, cc}, {{u0, v0}, {u1, v0}, {(u0 + u1) * 0.5, v1}},
                        0, true);
            } else {
                addFace(mesh, {a, b, cc, d},
                        {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}}, 0, true);
            }
        }
    }
    if (!full && caps) {
        std::vector<int> startFace;
        std::vector<int> endFace;
        std::vector<Vec2> uvs;
        for (std::size_t p = 0; p < m; ++p) {
            startFace.push_back(vertex(0, p));
            endFace.push_back(vertex(columns - 1, p));
            uvs.push_back({points[p].x, points[p].y});
        }
        addFace(mesh, startFace, uvs);
        std::reverse(endFace.begin(), endFace.end());
        std::reverse(uvs.begin(), uvs.end());
        addFace(mesh, endFace, uvs);
    }
    recalcNormals(mesh);
    return mesh;
}

Mesh makeSweep(const std::vector<Vec3>& path, double radius, int sides, bool caps) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    if (path.size() < 2) return mesh;
    const int n = std::max(3, sides);
    Vec3 prevTangent = (path[1] - path[0]).normalized();
    Vec3 normal = std::fabs(prevTangent.z) < 0.9
                      ? Vec3{0, 0, 1}.cross(prevTangent).normalized()
                      : Vec3{1, 0, 0}.cross(prevTangent).normalized();
    for (std::size_t pi = 0; pi < path.size(); ++pi) {
        Vec3 tangent;
        if (pi == 0) tangent = path[1] - path[0];
        else if (pi + 1 == path.size()) tangent = path[pi] - path[pi - 1];
        else tangent = path[pi + 1] - path[pi - 1];
        tangent = tangent.normalized();
        if (tangent.dot(prevTangent) < 0.0) tangent = tangent * -1.0;
        normal = (normal - tangent * normal.dot(tangent)).normalized();
        if (!std::isfinite(normal.x) || normal.length() < 0.5) {
            normal = std::fabs(tangent.z) < 0.9
                         ? Vec3{0, 0, 1}.cross(tangent).normalized()
                         : Vec3{1, 0, 0}.cross(tangent).normalized();
        }
        const Vec3 binormal = tangent.cross(normal).normalized();
        prevTangent = tangent;
        for (int i = 0; i < n; ++i) {
            const double a = 2.0 * PI * i / n;
            const Vec3 p = path[pi] + normal * (radius * std::cos(a)) +
                           binormal * (radius * std::sin(a));
            addVertex(mesh, p);
        }
    }
    const std::size_t rings = path.size();
    for (std::size_t r = 0; r + 1 < rings; ++r) {
        for (int i = 0; i < n; ++i) {
            const int j = (i + 1) % n;
            const int a = static_cast<int>(r * n + i);
            const int b = static_cast<int>(r * n + j);
            const int c = static_cast<int>((r + 1) * n + j);
            const int d = static_cast<int>((r + 1) * n + i);
            const double u0 = static_cast<double>(i) / n;
            const double u1 = static_cast<double>(i + 1) / n;
            const double v0 = static_cast<double>(r) / (rings - 1);
            const double v1 = static_cast<double>(r + 1) / (rings - 1);
            addFace(mesh, {a, b, c, d},
                    {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}}, 0, true);
        }
    }
    if (caps) {
        std::vector<int> start;
        std::vector<Vec2> startUv;
        for (int i = n - 1; i >= 0; --i) {
            start.push_back(i);
            startUv.push_back({0.5, 0.5});
        }
        addFace(mesh, start, startUv);
        std::vector<int> end;
        std::vector<Vec2> endUv;
        const int base = static_cast<int>((rings - 1) * n);
        for (int i = 0; i < n; ++i) {
            end.push_back(base + i);
            endUv.push_back({0.5, 0.5});
        }
        addFace(mesh, end, endUv);
    }
    recalcNormals(mesh);
    return mesh;
}

Mesh makeSphere(double radius, int segments, int rings) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    const int n = std::max(3, segments);
    const int m = std::max(2, rings);
    const int top = addVertex(mesh, {0.0, 0.0, radius});
    std::vector<int> ringStarts;
    for (int r = 1; r < m; ++r) {
        ringStarts.push_back(static_cast<int>(mesh.positions.size()));
        const double phi = PI * static_cast<double>(r) / m;
        const double z = radius * std::cos(phi);
        const double rr = radius * std::sin(phi);
        for (int s = 0; s < n; ++s) {
            const double theta = 2.0 * PI * static_cast<double>(s) / n;
            addVertex(mesh, {rr * std::cos(theta), rr * std::sin(theta), z});
        }
    }
    const int bottom = addVertex(mesh, {0.0, 0.0, -radius});
    const auto ringVertex = [&](int ring, int s) {
        return ringStarts[static_cast<std::size_t>(ring)] + (s % n);
    };
    for (int s = 0; s < n; ++s) {
        const double u0 = static_cast<double>(s) / n;
        const double u1 = static_cast<double>(s + 1) / n;
        addFace(mesh, {top, ringVertex(0, s), ringVertex(0, s + 1)},
                {{(u0 + u1) * 0.5, 1.0}, {u0, 1.0 - 1.0 / m}, {u1, 1.0 - 1.0 / m}});
    }
    for (int r = 0; r + 1 < static_cast<int>(ringStarts.size()); ++r) {
        const double v0 = 1.0 - static_cast<double>(r + 1) / m;
        const double v1 = 1.0 - static_cast<double>(r + 2) / m;
        for (int s = 0; s < n; ++s) {
            const double u0 = static_cast<double>(s) / n;
            const double u1 = static_cast<double>(s + 1) / n;
            addFace(mesh,
                    {ringVertex(r, s), ringVertex(r + 1, s),
                     ringVertex(r + 1, s + 1), ringVertex(r, s + 1)},
                    {{u0, v0}, {u0, v1}, {u1, v1}, {u1, v0}});
        }
    }
    const int lastRing = static_cast<int>(ringStarts.size()) - 1;
    for (int s = 0; s < n; ++s) {
        const double u0 = static_cast<double>(s) / n;
        const double u1 = static_cast<double>(s + 1) / n;
        addFace(mesh,
                {bottom, ringVertex(lastRing, s + 1), ringVertex(lastRing, s)},
                {{(u0 + u1) * 0.5, 0.0}, {u1, 1.0 / m}, {u0, 1.0 / m}});
    }
    return mesh;
}

Mesh makeIcosphere(double radius, int subdivisions) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    const double t = (1.0 + std::sqrt(5.0)) * 0.5;
    const std::vector<Vec3> base = {
        {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0},
        {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t},
        {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    for (const Vec3& p : base) addVertex(mesh, p.normalized() * radius);
    const std::vector<std::array<int, 3>> baseFaces = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11},
        {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9},
        {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    for (const auto& f : baseFaces) {
        addFace(mesh, {f[0], f[1], f[2]}, {{0, 0}, {1, 0}, {0.5, 1}});
    }
    for (int level = 0; level < subdivisions; ++level) {
        std::map<Edge, int> midpointCache;
        const auto midpoint = [&](int a, int b) {
            const Edge key = canonicalEdge(a, b);
            auto found = midpointCache.find(key);
            if (found != midpointCache.end()) return found->second;
            const Vec3 p = (mesh.positions[static_cast<std::size_t>(a)] +
                            mesh.positions[static_cast<std::size_t>(b)]) * 0.5;
            const int index = addVertex(mesh, p.normalized() * radius);
            midpointCache[key] = index;
            return index;
        };
        std::vector<Face> next;
        for (const Face& face : mesh.faces) {
            const int a = face.vertices[0];
            const int b = face.vertices[1];
            const int c = face.vertices[2];
            const int ab = midpoint(a, b);
            const int bc = midpoint(b, c);
            const int ca = midpoint(c, a);
            const int material = face.material_slot;
            Face f1{{a, ab, ca}, {{0, 0}, {0.5, 0}, {0, 0.5}}, material, face.smooth};
            Face f2{{b, bc, ab}, {{1, 0}, {0.5, 0.5}, {0.5, 0}}, material, face.smooth};
            Face f3{{c, ca, bc}, {{0.5, 1}, {0, 0.5}, {0.5, 0.5}}, material, face.smooth};
            Face f4{{ab, bc, ca}, {{0.5, 0}, {0.5, 0.5}, {0, 0.5}}, material, face.smooth};
            next.push_back(std::move(f1));
            next.push_back(std::move(f2));
            next.push_back(std::move(f3));
            next.push_back(std::move(f4));
        }
        mesh.faces = std::move(next);
    }
    recalcNormals(mesh);
    return mesh;
}

Mesh makeTorus(double majorRadius, double minorRadius,
               int majorSegments, int minorSegments) {
    Mesh mesh;
    ensureDefaultMaterial(mesh);
    const int nu = std::max(3, majorSegments);
    const int nv = std::max(3, minorSegments);
    for (int i = 0; i < nu; ++i) {
        const double u = 2.0 * PI * i / nu;
        for (int j = 0; j < nv; ++j) {
            const double v = 2.0 * PI * j / nv;
            const double r = majorRadius + minorRadius * std::cos(v);
            addVertex(mesh, {r * std::cos(u), r * std::sin(u),
                             minorRadius * std::sin(v)});
        }
    }
    const auto at = [nu, nv](int i, int j) { return (i % nu) * nv + (j % nv); };
    for (int i = 0; i < nu; ++i) {
        for (int j = 0; j < nv; ++j) {
            const double u0 = static_cast<double>(i) / nu;
            const double u1 = static_cast<double>(i + 1) / nu;
            const double v0 = static_cast<double>(j) / nv;
            const double v1 = static_cast<double>(j + 1) / nv;
            addFace(mesh, {at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)},
                    {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}});
        }
    }
    return mesh;
}

// --- Geometry queries --------------------------------------------------------

Vec3 faceNormal(const Mesh& mesh, int faceIndex) {
    if (!validFace(mesh, faceIndex)) return {};
    return computeNewellNormal(mesh, mesh.faces[static_cast<std::size_t>(faceIndex)])
        .normalized();
}

double faceArea(const Mesh& mesh, int faceIndex) {
    if (!validFace(mesh, faceIndex)) return 0.0;
    const Vec3 normal =
        computeNewellNormal(mesh, mesh.faces[static_cast<std::size_t>(faceIndex)]);
    return normal.length() * 0.5;
}

Vec3 faceCentroid(const Mesh& mesh, int faceIndex) {
    if (!validFace(mesh, faceIndex)) return {};
    const Face& face = mesh.faces[static_cast<std::size_t>(faceIndex)];
    if (face.vertices.empty()) return {};
    Vec3 sum{};
    for (int vi : face.vertices) sum += mesh.positions[static_cast<std::size_t>(vi)];
    return sum / static_cast<double>(face.vertices.size());
}

std::vector<std::vector<Vec3>> computeCornerNormals(const Mesh& mesh) {
    std::vector<Vec3> faceNorms(mesh.faces.size());
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        faceNorms[fi] = faceNormal(mesh, static_cast<int>(fi));
    }
    std::vector<Vec3> smoothAccum(mesh.positions.size());
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        if (!mesh.faces[fi].smooth) continue;
        const double area = std::max(faceArea(mesh, static_cast<int>(fi)), 1e-12);
        const Vec3 weighted = faceNorms[fi] * area;
        for (int vi : mesh.faces[fi].vertices) {
            if (vi >= 0 && static_cast<std::size_t>(vi) < smoothAccum.size()) {
                smoothAccum[static_cast<std::size_t>(vi)] += weighted;
            }
        }
    }
    std::vector<std::vector<Vec3>> normals(mesh.faces.size());
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        const Face& face = mesh.faces[fi];
        normals[fi].resize(face.vertices.size());
        for (std::size_t ci = 0; ci < face.vertices.size(); ++ci) {
            if (face.smooth) {
                const Vec3 averaged =
                    smoothAccum[static_cast<std::size_t>(face.vertices[ci])].normalized();
                normals[fi][ci] = averaged.lengthSquared() > 0.0 ? averaged : faceNorms[fi];
            } else {
                normals[fi][ci] = faceNorms[fi];
            }
        }
    }
    return normals;
}

MeshStats computeStats(const Mesh& mesh) {
    MeshStats stats;
    stats.vertices = mesh.positions.size();
    stats.faces = mesh.faces.size();
    std::map<Edge, int> edgeCounts;
    for (const Face& face : mesh.faces) {
        if (face.vertices.size() >= 3) {
            stats.triangles += face.vertices.size() - 2;
        }
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            const int a = face.vertices[i];
            const int b = face.vertices[(i + 1) % face.vertices.size()];
            if (a != b) ++edgeCounts[canonicalEdge(a, b)];
        }
    }
    stats.edges = edgeCounts.size();
    for (const auto& entry : edgeCounts) {
        if (entry.second == 1) ++stats.boundary_edges;
        if (entry.second > 2) ++stats.non_manifold_edges;
    }
    stats.closed = stats.edges > 0 && stats.boundary_edges == 0 &&
                   stats.non_manifold_edges == 0;
    return stats;
}

// --- Selection ---------------------------------------------------------------

FaceSet allFaces(const Mesh& mesh) {
    FaceSet result;
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        result.insert(static_cast<int>(i));
    }
    return result;
}

FaceSet selectFacesByNormal(const Mesh& mesh, char axis,
                            double minComponent, double maxComponent) {
    const char a = normalizeAxis(axis);
    FaceSet result;
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        const double component =
            axisComponent(faceNormal(mesh, static_cast<int>(i)), a);
        if (component >= minComponent && component <= maxComponent) {
            result.insert(static_cast<int>(i));
        }
    }
    return result;
}

FaceSet selectFacesByMaterial(const Mesh& mesh, int slot) {
    FaceSet result;
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        if (mesh.faces[i].material_slot == slot) result.insert(static_cast<int>(i));
    }
    return result;
}

FaceSet selectFacesByArea(const Mesh& mesh, double minArea, double maxArea) {
    FaceSet result;
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        const double area = faceArea(mesh, static_cast<int>(i));
        if (area >= minArea && area <= maxArea) result.insert(static_cast<int>(i));
    }
    return result;
}

FaceSet selectFacesByPosition(const Mesh& mesh, char axis,
                              double minValue, double maxValue) {
    const char a = normalizeAxis(axis);
    FaceSet result;
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        const double value =
            axisComponent(faceCentroid(mesh, static_cast<int>(i)), a);
        if (value >= minValue && value <= maxValue) {
            result.insert(static_cast<int>(i));
        }
    }
    return result;
}

FaceSet selectConnectedFaces(const Mesh& mesh, int seed) {
    FaceSet result;
    if (!validFace(mesh, seed)) return result;
    const auto edgeFaces = buildEdgeFaces(mesh);
    std::vector<bool> visited(mesh.faces.size(), false);
    std::queue<int> queue;
    visited[static_cast<std::size_t>(seed)] = true;
    queue.push(seed);
    while (!queue.empty()) {
        const int current = queue.front();
        queue.pop();
        result.insert(current);
        const Face& face = mesh.faces[static_cast<std::size_t>(current)];
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            const int a = face.vertices[i];
            const int b = face.vertices[(i + 1) % face.vertices.size()];
            const auto found = edgeFaces.find(canonicalEdge(a, b));
            if (found == edgeFaces.end()) continue;
            for (int neighbour : found->second) {
                if (!visited[static_cast<std::size_t>(neighbour)]) {
                    visited[static_cast<std::size_t>(neighbour)] = true;
                    queue.push(neighbour);
                }
            }
        }
    }
    return result;
}

EdgeSet allEdges(const Mesh& mesh) {
    EdgeSet result;
    for (const Face& face : mesh.faces) {
        const EdgeSet faceEdges = edgesOfFace(face);
        result.insert(faceEdges.begin(), faceEdges.end());
    }
    return result;
}

EdgeSet boundaryEdges(const Mesh& mesh) {
    EdgeSet result;
    for (const auto& entry : buildEdgeFaces(mesh)) {
        if (entry.second.size() == 1) result.insert(entry.first);
    }
    return result;
}

EdgeSet sharpEdges(const Mesh& mesh, double angleDegrees) {
    EdgeSet result;
    const double threshold = std::cos(angleDegrees * PI / 180.0);
    for (const auto& entry : buildEdgeFaces(mesh)) {
        if (entry.second.size() != 2) continue;
        const Vec3 n0 = faceNormal(mesh, entry.second[0]);
        const Vec3 n1 = faceNormal(mesh, entry.second[1]);
        if (n0.dot(n1) < threshold) result.insert(entry.first);
    }
    return result;
}

void setSmooth(Mesh& mesh, bool smooth, const FaceSet* faces) {
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        if (faces != nullptr && faces->count(static_cast<int>(i)) == 0) continue;
        mesh.faces[i].smooth = smooth;
    }
}

void autoSmooth(Mesh& mesh, double angleDegrees, const FaceSet* faces) {
    const double threshold = std::cos(std::clamp(angleDegrees, 0.0, 180.0) * PI / 180.0);
    const auto edgeFaces = buildEdgeFaces(mesh);
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        if (faces != nullptr && faces->count(static_cast<int>(fi)) == 0) continue;
        bool smooth = false;
        const EdgeSet edges = edgesOfFace(mesh.faces[fi]);
        for (const Edge& edge : edges) {
            const auto found = edgeFaces.find(canonicalEdge(edge.first, edge.second));
            if (found == edgeFaces.end()) continue;
            for (int neighbour : found->second) {
                if (neighbour == static_cast<int>(fi)) continue;
                const Vec3 n0 = faceNormal(mesh, static_cast<int>(fi));
                const Vec3 n1 = faceNormal(mesh, neighbour);
                if (n0.dot(n1) >= threshold) smooth = true;
            }
        }
        mesh.faces[fi].smooth = smooth;
    }
}

EdgeSet edgesOfFace(const Face& face) {
    EdgeSet result;
    const std::size_t n = face.vertices.size();
    for (std::size_t i = 0; i < n; ++i) {
        result.insert(canonicalEdge(face.vertices[i], face.vertices[(i + 1) % n]));
    }
    return result;
}

EdgeSet edgesOfFaces(const Mesh& mesh, const FaceSet& faces) {
    EdgeSet result;
    for (int fi : faces) {
        if (!validFace(mesh, fi)) continue;
        const EdgeSet faceEdges = edgesOfFace(mesh.faces[static_cast<std::size_t>(fi)]);
        result.insert(faceEdges.begin(), faceEdges.end());
    }
    return result;
}

FaceSet facesOfEdges(const Mesh& mesh, const EdgeSet& edges) {
    FaceSet result;
    const auto edgeFaces = buildEdgeFaces(mesh);
    for (const Edge& edge : edges) {
        const auto found = edgeFaces.find(canonicalEdge(edge.first, edge.second));
        if (found == edgeFaces.end()) continue;
        result.insert(found->second.begin(), found->second.end());
    }
    return result;
}

VertexSet verticesOfFaces(const Mesh& mesh, const FaceSet& faces) {
    VertexSet result;
    for (int fi : faces) {
        if (!validFace(mesh, fi)) continue;
        for (int vi : mesh.faces[static_cast<std::size_t>(fi)].vertices) {
            result.insert(vi);
        }
    }
    return result;
}

// --- Transforms and placement ------------------------------------------------

void transformMesh(Mesh& mesh, const Mat4& matrix) {
    for (Vec3& p : mesh.positions) p = matrix.transformPoint(p);
    const Vec3 c0{matrix.m[0], matrix.m[1], matrix.m[2]};
    const Vec3 c1{matrix.m[4], matrix.m[5], matrix.m[6]};
    const Vec3 c2{matrix.m[8], matrix.m[9], matrix.m[10]};
    if (c0.cross(c1).dot(c2) < 0.0) {
        for (Face& face : mesh.faces) reverseFace(face);
    }
}

void moveMesh(Mesh& mesh, const Vec3& offset) {
    for (Vec3& p : mesh.positions) p += offset;
}

void rotateMesh(Mesh& mesh, const Vec3& degrees, const Vec3& pivot) {
    const Mat4 matrix = Mat4::translation(pivot) * Mat4::rotation(degrees) *
                        Mat4::translation(-pivot);
    transformMesh(mesh, matrix);
}

void scaleMesh(Mesh& mesh, const Vec3& factors, const Vec3& pivot) {
    const Mat4 matrix = Mat4::translation(pivot) * Mat4::scaling(factors) *
                        Mat4::translation(-pivot);
    transformMesh(mesh, matrix);
}

void mirrorMesh(Mesh& mesh, char axis) {
    const char a = normalizeAxis(axis);
    if (a == 'x') transformMesh(mesh, Mat4::mirrorX());
    if (a == 'y') transformMesh(mesh, Mat4::mirrorY());
    if (a == 'z') transformMesh(mesh, Mat4::mirrorZ());
}

void alignMesh(Mesh& mesh, char axis, const std::string& mode, double target) {
    if (mesh.positions.empty()) return;
    const char a = normalizeAxis(axis);
    const auto component = [a](const Vec3& p) { return axisComponent(p, a); };
    double minimum = component(mesh.positions.front());
    double maximum = minimum;
    for (const Vec3& p : mesh.positions) {
        minimum = std::min(minimum, component(p));
        maximum = std::max(maximum, component(p));
    }
    double current = minimum;
    if (mode == "max") {
        current = maximum;
    } else if (mode == "center" || mode == "centre") {
        current = (minimum + maximum) * 0.5;
    }
    const double delta = target - current;
    if (a == 'x') moveMesh(mesh, {delta, 0.0, 0.0});
    if (a == 'y') moveMesh(mesh, {0.0, delta, 0.0});
    if (a == 'z') moveMesh(mesh, {0.0, 0.0, delta});
}

void alignZ0(Mesh& mesh) { alignMesh(mesh, 'z', "min", 0.0); }

void snapMesh(Mesh& mesh, double step) {
    if (step <= 0.0) return;
    for (Vec3& p : mesh.positions) {
        p.x = std::round(p.x / step) * step;
        p.y = std::round(p.y / step) * step;
        p.z = std::round(p.z / step) * step;
    }
}

// --- Direct edits ------------------------------------------------------------

bool extrudeFaces(Mesh& mesh, const FaceSet& faces, double distance,
                  std::string* error) {
    if (faces.empty()) {
        setError(error, "extrude requires a non-empty face selection");
        return false;
    }
    for (int fi : faces) {
        if (!validFace(mesh, fi)) {
            setError(error, "face selection contains an out-of-range index");
            return false;
        }
    }
    std::map<int, Vec3> vertexNormals;
    std::map<Edge, int> selectedEdgeCounts;
    for (int fi : faces) {
        const Face& face = mesh.faces[static_cast<std::size_t>(fi)];
        const Vec3 normal = faceNormal(mesh, fi);
        for (int vi : face.vertices) vertexNormals[vi] += normal;
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            const int a = face.vertices[i];
            const int b = face.vertices[(i + 1) % face.vertices.size()];
            ++selectedEdgeCounts[canonicalEdge(a, b)];
        }
    }
    std::map<int, int> duplicate;
    for (const auto& entry : vertexNormals) {
        const Vec3 direction =
            entry.second.lengthSquared() > 0.0 ? entry.second.normalized() : Vec3{};
        const int index = addVertex(
            mesh, mesh.positions[static_cast<std::size_t>(entry.first)] +
                      direction * distance);
        duplicate[entry.first] = index;
    }
    std::vector<Face> rebuilt;
    rebuilt.reserve(mesh.faces.size() + selectedEdgeCounts.size());
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        Face face = mesh.faces[fi];
        if (faces.count(static_cast<int>(fi)) == 0) {
            rebuilt.push_back(std::move(face));
            continue;
        }
        Face top = face;
        for (int& vi : top.vertices) vi = duplicate[vi];
        rebuilt.push_back(std::move(top));
        const std::size_t n = face.vertices.size();
        for (std::size_t i = 0; i < n; ++i) {
            const int a = face.vertices[i];
            const int b = face.vertices[(i + 1) % n];
            if (selectedEdgeCounts[canonicalEdge(a, b)] != 1) continue;
            Face side;
            side.vertices = {a, b, duplicate[b], duplicate[a]};
            side.uvs = {{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
            side.material_slot = face.material_slot;
            side.smooth = face.smooth;
            rebuilt.push_back(std::move(side));
        }
    }
    mesh.faces = std::move(rebuilt);
    return true;
}

bool insetFaces(Mesh& mesh, const FaceSet& faces, double amount,
                std::string* error) {
    if (faces.empty()) {
        setError(error, "inset requires a non-empty face selection");
        return false;
    }
    if (amount <= 0.0 || amount >= 1.0) {
        setError(error, "inset amount must be between 0 and 1 (exclusive)");
        return false;
    }
    for (int fi : faces) {
        if (!validFace(mesh, fi)) {
            setError(error, "face selection contains an out-of-range index");
            return false;
        }
    }
    for (int fi : faces) {
        Face& face = mesh.faces[static_cast<std::size_t>(fi)];
        if (face.vertices.size() < 3) {
            setError(error, "cannot inset a face with fewer than three vertices");
            return false;
        }
        const Vec3 center = faceCentroid(mesh, fi);
        const bool hasUvs = face.uvs.size() == face.vertices.size();
        std::vector<int> innerVerts;
        std::vector<Vec2> innerUvs;
        Vec2 uvCenter{};
        if (hasUvs) {
            for (const Vec2& uv : face.uvs) uvCenter += uv;
            uvCenter = uvCenter / static_cast<double>(face.uvs.size());
        }
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            const Vec3 original = mesh.positions[static_cast<std::size_t>(
                face.vertices[i])];
            const int index = addVertex(mesh, lerp(original, center, amount));
            innerVerts.push_back(index);
            if (hasUvs) innerUvs.push_back(lerp(uvCenter, face.uvs[i], 1.0 - amount));
        }
        Face inner;
        inner.vertices = innerVerts;
        inner.uvs = innerUvs;
        inner.material_slot = face.material_slot;
        inner.smooth = face.smooth;
        const Face original = face;
        const std::size_t n = original.vertices.size();
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t j = (i + 1) % n;
            Face side;
            side.vertices = {original.vertices[i], original.vertices[j],
                             inner.vertices[j], inner.vertices[i]};
            if (hasUvs) {
                side.uvs = {original.uvs[i], original.uvs[j],
                            inner.uvs[j], inner.uvs[i]};
            }
            side.material_slot = original.material_slot;
            side.smooth = original.smooth;
            mesh.faces.push_back(std::move(side));
        }
        mesh.faces[static_cast<std::size_t>(fi)] = std::move(inner);
    }
    return true;
}

bool bevelEdges(Mesh& mesh, const EdgeSet& edges, double amount,
                int segments, std::string* error) {
    if (edges.empty()) {
        setError(error, "bevel requires a non-empty edge selection");
        return false;
    }
    if (amount <= 0.0) {
        setError(error, "bevel amount must be positive");
        return false;
    }
    if (segments < 1) segments = 1;
    const auto edgeFacesMap = buildEdgeFaces(mesh);
    for (const Edge& edge : edges) {
        const auto found = edgeFacesMap.find(canonicalEdge(edge.first, edge.second));
        if (found == edgeFacesMap.end() || found->second.size() != 2) {
            setError(error, "bevel requires manifold edges with two adjacent faces");
            return false;
        }
    }
    struct PVertex {
        Vec3 pos;
        Vec2 uv;
    };
    const auto samePoint = [](const Vec3& a, const Vec3& b) {
        return (a - b).lengthSquared() <= 1e-16;
    };
    const auto samePVertex = [&](const PVertex& a, const PVertex& b) {
        return samePoint(a.pos, b.pos);
    };
    const auto clipPolygon = [&](const std::vector<PVertex>& poly, const Vec3& origin,
                                 const Vec3& inward, double distance) {
        std::vector<PVertex> out;
        if (poly.empty()) return out;
        const auto signedDistance = [&](const PVertex& vertex) {
            return (vertex.pos - origin).dot(inward) - distance;
        };
        const auto interpolate = [&](const PVertex& a, const PVertex& b, double t) {
            return PVertex{lerp(a.pos, b.pos, t), lerp(a.uv, b.uv, t)};
        };
        const std::size_t n = poly.size();
        for (std::size_t i = 0; i < n; ++i) {
            const PVertex& s = poly[i];
            const PVertex& e = poly[(i + 1) % n];
            const double ds = signedDistance(s);
            const double de = signedDistance(e);
            const bool inS = ds >= -1e-10;
            const bool inE = de >= -1e-10;
            if (inS && inE) {
                out.push_back(e);
            } else if (inS != inE) {
                const double denom = ds - de;
                const double t = std::fabs(denom) > 1e-15 ? ds / denom : 0.0;
                const PVertex intersection = interpolate(s, e, t);
                if (inS) {
                    out.push_back(intersection);
                } else {
                    out.push_back(intersection);
                    out.push_back(e);
                }
            }
        }
        std::vector<PVertex> deduped;
        for (const PVertex& vertex : out) {
            if (deduped.empty() || !samePVertex(deduped.back(), vertex)) {
                deduped.push_back(vertex);
            }
        }
        if (deduped.size() > 1 && samePVertex(deduped.front(), deduped.back())) {
            deduped.pop_back();
        }
        return deduped;
    };
    struct Polygon {
        std::vector<PVertex> vertices;
        int material = 0;
        bool smooth = false;
    };
    std::vector<Polygon> polygons;
    polygons.reserve(mesh.faces.size() + edges.size() * 2);
    std::vector<PVertex> allInsertions;
    std::map<Edge, std::vector<std::pair<PVertex, PVertex>>> stripEdges;
    std::set<int> touchedVertices;
    for (const Edge& edge : edges) {
        touchedVertices.insert(edge.first);
        touchedVertices.insert(edge.second);
    }
    const auto recordInsertion = [&](const PVertex& vertex) {
        for (const PVertex& existing : allInsertions) {
            if (samePoint(existing.pos, vertex.pos)) return;
        }
        allInsertions.push_back(vertex);
    };
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        const Face& face = mesh.faces[fi];
        if (face.vertices.size() < 3) continue;
        std::vector<PVertex> poly;
        poly.reserve(face.vertices.size());
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            PVertex vertex;
            vertex.pos = mesh.positions[static_cast<std::size_t>(face.vertices[i])];
            vertex.uv = i < face.uvs.size() ? face.uvs[i] : Vec2{};
            poly.push_back(vertex);
        }
        const Vec3 normal = faceNormal(mesh, static_cast<int>(fi));
        bool degenerate = normal.lengthSquared() <= 1e-20;
        if (!degenerate) {
            const std::size_t n = face.vertices.size();
            for (std::size_t i = 0; i < n && !degenerate; ++i) {
                const int a = face.vertices[i];
                const int b = face.vertices[(i + 1) % n];
                const Edge key = canonicalEdge(a, b);
                if (edges.count(key) == 0) continue;
                const Vec3 p0 = mesh.positions[static_cast<std::size_t>(a)];
                const Vec3 p1 = mesh.positions[static_cast<std::size_t>(b)];
                const Vec3 direction = p1 - p0;
                const Vec3 inward = normal.cross(direction).normalized();
                if (inward.lengthSquared() <= 1e-20) {
                    degenerate = true;
                    break;
                }
                poly = clipPolygon(poly, p0, inward, amount);
                if (poly.size() < 3) {
                    degenerate = true;
                    break;
                }
            }
        }
        if (degenerate) {
            setError(error, "bevel amount is too large for face " + std::to_string(fi));
            return false;
        }
        if (!degenerate) {
            const std::size_t n = face.vertices.size();
            for (std::size_t i = 0; i < n; ++i) {
                const int a = face.vertices[i];
                const int b = face.vertices[(i + 1) % n];
                const Edge key = canonicalEdge(a, b);
                if (edges.count(key) == 0) continue;
                const Vec3 p0 = mesh.positions[static_cast<std::size_t>(a)];
                const Vec3 p1 = mesh.positions[static_cast<std::size_t>(b)];
                const Vec3 direction = p1 - p0;
                const double edgeLength = direction.length();
                if (edgeLength <= 1e-12) continue;
                const Vec3 edgeDir = direction / edgeLength;
                const Vec3 inward = faceNormal(mesh, static_cast<int>(fi)).cross(direction).normalized();
                std::pair<PVertex, PVertex> stripEdge;
                bool foundStrip = false;
                const auto onOffset = [&](const PVertex& v) {
                    const double dPlane = (v.pos - p0).dot(inward) - amount;
                    if (std::fabs(dPlane) > 1e-6) return false;
                    const double t = (v.pos - p0).dot(edgeDir);
                    return t >= -1e-5 && t <= edgeLength + 1e-5;
                };
                for (std::size_t k = 0; k < poly.size() && !foundStrip; ++k) {
                    const PVertex& c = poly[k];
                    const PVertex& d = poly[(k + 1) % poly.size()];
                    if (onOffset(c) && onOffset(d)) {
                        stripEdge = {c, d};
                        foundStrip = true;
                    }
                }
                if (!foundStrip) {
                    setError(error, "bevel could not resolve edge strip for face " +
                                        std::to_string(fi));
                    return false;
                }
                stripEdges[key].push_back(stripEdge);
            }
        }
        for (const PVertex& vertex : poly) {
            for (std::size_t i = 0; i < face.vertices.size(); ++i) {
                const Vec3& a = mesh.positions[static_cast<std::size_t>(face.vertices[i])];
                const Vec3& b = mesh.positions[static_cast<std::size_t>(
                    face.vertices[(i + 1) % face.vertices.size()])];
                if (samePoint(vertex.pos, a) || samePoint(vertex.pos, b)) continue;
                const Vec3 ab = b - a;
                const double len2 = ab.lengthSquared();
                if (len2 <= 1e-20) continue;
                const double t = (vertex.pos - a).dot(ab) / len2;
                if (t <= 1e-5 || t >= 1.0 - 1e-5) continue;
                const Vec3 closest = a + ab * t;
                if ((vertex.pos - closest).length() <= 1e-6) recordInsertion(vertex);
            }
        }
        polygons.push_back(Polygon{std::move(poly), face.material_slot, face.smooth});
    }
    // Insert newly created boundary points into neighbouring face boundaries.
    for (Polygon& polygon : polygons) {
        std::vector<PVertex> expanded;
        const std::size_t n = polygon.vertices.size();
        for (std::size_t i = 0; i < n; ++i) {
            const PVertex& a = polygon.vertices[i];
            const PVertex& b = polygon.vertices[(i + 1) % n];
            expanded.push_back(a);
            std::vector<std::pair<double, PVertex>> insertions;
            const Vec3 ab = b.pos - a.pos;
            const double len2 = ab.lengthSquared();
            if (len2 <= 1e-20) continue;
            for (const PVertex& point : allInsertions) {
                if (samePoint(point.pos, a.pos) || samePoint(point.pos, b.pos)) continue;
                const double t = (point.pos - a.pos).dot(ab) / len2;
                if (t <= 1e-6 || t >= 1.0 - 1e-6) continue;
                const Vec3 closest = a.pos + ab * t;
                if ((point.pos - closest).length() <= 1e-6) {
                    insertions.emplace_back(t, point);
                }
            }
            std::sort(insertions.begin(), insertions.end(),
                      [](const auto& left, const auto& right) {
                          return left.first < right.first;
                      });
            for (const auto& insertion : insertions) expanded.push_back(insertion.second);
        }
        polygon.vertices = std::move(expanded);
    }
    // Remove original corner vertices that were cut away by bevel cuts.
    for (Polygon& polygon : polygons) {
        std::vector<PVertex> filtered;
        const std::size_t n = polygon.vertices.size();
        for (std::size_t i = 0; i < n; ++i) {
            const PVertex& current = polygon.vertices[i];
            const PVertex& prev = polygon.vertices[(i + n - 1) % n];
            const PVertex& next = polygon.vertices[(i + 1) % n];
            int matchedOriginal = -1;
            for (const auto& entry : mesh.positions) {
                (void)entry;
                break;
            }
            for (std::size_t vi = 0; vi < mesh.positions.size(); ++vi) {
                if (samePoint(mesh.positions[vi], current.pos)) {
                    matchedOriginal = static_cast<int>(vi);
                    break;
                }
            }
            bool drop = false;
            if (matchedOriginal >= 0 && touchedVertices.count(matchedOriginal) != 0) {
                bool prevIsOriginal = false;
                bool nextIsOriginal = false;
                for (const Vec3& p : mesh.positions) {
                    if (samePoint(p, prev.pos)) prevIsOriginal = true;
                    if (samePoint(p, next.pos)) nextIsOriginal = true;
                }
                if (!prevIsOriginal && !nextIsOriginal) drop = true;
            }
            if (!drop) filtered.push_back(current);
        }
        polygon.vertices = std::move(filtered);
    }
    // Add bevel strips along each selected edge.
    for (const Edge& edge : edges) {
        const Edge key = canonicalEdge(edge.first, edge.second);
        const auto found = stripEdges.find(key);
        if (found == stripEdges.end() || found->second.size() != 2) {
            setError(error, "failed to construct bevel strip for edge");
            return false;
        }
        const std::pair<PVertex, PVertex> first = found->second[0];
        std::pair<PVertex, PVertex> second = found->second[1];
        const auto pairDistance = [](const Vec3& a, const Vec3& b,
                                     const Vec3& c, const Vec3& d) {
            return (a - b).lengthSquared() + (c - d).lengthSquared();
        };
        // Adjacent face loops should traverse the shared edge in opposite
        // directions. If they do not, flip the second edge so the strip has
        // coherent winding on both sides.
        if (pairDistance(first.first.pos, second.second.pos,
                         first.second.pos, second.first.pos) >
            pairDistance(first.first.pos, second.first.pos,
                         first.second.pos, second.second.pos)) {
            std::swap(second.first, second.second);
        }
        Polygon strip;
        strip.vertices = {first.second, first.first, second.second, second.first};
        strip.vertices[0].uv = {0.0, 0.0};
        strip.vertices[1].uv = {1.0, 0.0};
        strip.vertices[2].uv = {1.0, 1.0};
        strip.vertices[3].uv = {0.0, 1.0};
        const auto adjacent = edgeFacesMap.find(key);
        strip.material = adjacent == edgeFacesMap.end() ||
                                 adjacent->second.empty()
                             ? 0
                             : mesh.faces[static_cast<std::size_t>(adjacent->second[0])]
                                   .material_slot;
        polygons.push_back(std::move(strip));
    }
    // Fill new boundary loops that represent holes at beveled corners.
    const auto quantized = [](const Vec3& p) {
        return std::to_string(std::llround(p.x * 1e9)) + ":" +
               std::to_string(std::llround(p.y * 1e9)) + ":" +
               std::to_string(std::llround(p.z * 1e9));
    };
    std::map<std::pair<std::string, std::string>, int> edgeUse;
    std::map<std::pair<std::string, std::string>, int> directedUse;
    std::map<std::string, PVertex> pointByKey;
    std::map<std::string, int> polygonIndexByPoint;
    for (std::size_t pi = 0; pi < polygons.size(); ++pi) {
        const Polygon& polygon = polygons[pi];
        for (const PVertex& vertex : polygon.vertices) {
            pointByKey[quantized(vertex.pos)] = vertex;
        }
        for (std::size_t i = 0; i < polygon.vertices.size(); ++i) {
            const std::string k0 = quantized(polygon.vertices[i].pos);
            const std::string k1 =
                quantized(polygon.vertices[(i + 1) % polygon.vertices.size()].pos);
            if (k0 == k1) continue;
            const auto key = k0 < k1 ? std::make_pair(k0, k1)
                                     : std::make_pair(k1, k0);
            ++edgeUse[key];
            ++directedUse[std::make_pair(k0, k1)];
            polygonIndexByPoint[k0] = static_cast<int>(pi);
        }
    }
    std::map<std::string, std::vector<std::string>> boundaryAdjacency;
    for (const auto& entry : edgeUse) {
        if (entry.second != 1) continue;
        std::string from = entry.first.first;
        std::string to = entry.first.second;
        if (directedUse[{from, to}] == 0) std::swap(from, to);
        // A cap must traverse the boundary in the opposite direction to the
        // adjacent face edge.
        boundaryAdjacency[to].push_back(from);
    }
    std::set<std::string> visitedPoints;
    for (const auto& entry : boundaryAdjacency) {
        if (visitedPoints.count(entry.first) != 0) continue;
        std::vector<std::string> loop;
        std::string current = entry.first;
        std::string previous;
        bool closedLoop = false;
        while (true) {
            loop.push_back(current);
            visitedPoints.insert(current);
            const auto nextIt = boundaryAdjacency.find(current);
            if (nextIt == boundaryAdjacency.end() || nextIt->second.empty()) break;
            std::string next;
            for (const std::string& candidate : nextIt->second) {
                if (candidate != current) {
                    next = candidate;
                    break;
                }
            }
            if (next.empty()) break;
            if (next == entry.first) {
                closedLoop = true;
                break;
            }
            if (visitedPoints.count(next) != 0) break;
            previous = current;
            current = next;
        }
        if (!closedLoop || loop.size() < 3) continue;
        Polygon cap;
        for (const std::string& key : loop) cap.vertices.push_back(pointByKey[key]);
        Vec3 areaNormal{};
        for (std::size_t i = 0; i < cap.vertices.size(); ++i) {
            const Vec3& a = cap.vertices[i].pos;
            const Vec3& b = cap.vertices[(i + 1) % cap.vertices.size()].pos;
            areaNormal.x += (a.y - b.y) * (a.z + b.z);
            areaNormal.y += (a.z - b.z) * (a.x + b.x);
            areaNormal.z += (a.x - b.x) * (a.y + b.y);
        }
        if (areaNormal.lengthSquared() <= 1e-20) continue;
        for (std::size_t i = 0; i < cap.vertices.size(); ++i) {
            cap.vertices[i].uv = {0.0, 0.0};
        }
        int material = 0;
        auto polyIt = polygonIndexByPoint.find(loop.front());
        if (polyIt != polygonIndexByPoint.end()) {
            material = polygons[static_cast<std::size_t>(polyIt->second)].material;
        }
        cap.material = material;
        polygons.push_back(std::move(cap));
    }
    // Build the final mesh with deterministic position welding.
    Mesh result;
    result.materials = mesh.materials;
    ensureDefaultMaterial(result);
    std::map<std::string, int> welded;
    const auto addPVertex = [&](const PVertex& vertex) {
        const std::string key = quantized(vertex.pos);
        auto found = welded.find(key);
        if (found != welded.end()) return found->second;
        const int index = static_cast<int>(result.positions.size());
        result.positions.push_back(vertex.pos);
        welded[key] = index;
        return index;
    };
    for (const Polygon& polygon : polygons) {
        if (polygon.vertices.size() < 3) continue;
        bool hasArea = false;
        for (std::size_t i = 0; i < polygon.vertices.size(); ++i) {
            const Vec3& a = polygon.vertices[i].pos;
            const Vec3& b = polygon.vertices[(i + 1) % polygon.vertices.size()].pos;
            const Vec3& c = polygon.vertices[(i + 2) % polygon.vertices.size()].pos;
            if ((b - a).cross(c - a).lengthSquared() > 1e-20) {
                hasArea = true;
                break;
            }
        }
        if (!hasArea) continue;
        Face face;
        for (const PVertex& vertex : polygon.vertices) {
            face.vertices.push_back(addPVertex(vertex));
            face.uvs.push_back(vertex.uv);
        }
        face.material_slot = polygon.material;
        face.smooth = polygon.smooth;
        result.faces.push_back(std::move(face));
    }
    mesh = std::move(result);
    recalcNormals(mesh);
    return true;
}
bool subdivideFaces(Mesh& mesh, const FaceSet& faces, int cuts,
                    std::string* error) {
    if (faces.empty()) {
        setError(error, "subdivide requires a non-empty face selection");
        return false;
    }
    for (int fi : faces) {
        if (!validFace(mesh, fi)) {
            setError(error, "face selection contains an out-of-range index");
            return false;
        }
    }
    if (cuts < 1) cuts = 1;
    FaceSet active = faces;
    for (int cut = 0; cut < cuts; ++cut) {
        std::map<Edge, int> edgeMidpoint;
        std::map<Edge, Vec2> edgeMidpointUv;
        const auto midpointFor = [&](int faceIndex, std::size_t corner) {
            const Face& face = mesh.faces[static_cast<std::size_t>(faceIndex)];
            const int a = face.vertices[corner];
            const int b = face.vertices[(corner + 1) % face.vertices.size()];
            const Edge key = canonicalEdge(a, b);
            auto found = edgeMidpoint.find(key);
            if (found != edgeMidpoint.end()) {
                if (edgeMidpointUv.find(key) == edgeMidpointUv.end() &&
                    face.uvs.size() == face.vertices.size()) {
                    const std::size_t n = face.uvs.size();
                    edgeMidpointUv[key] =
                        (face.uvs[corner] + face.uvs[(corner + 1) % n]) * 0.5;
                }
                return found->second;
            }
            const int index = addVertex(
                mesh, (mesh.positions[static_cast<std::size_t>(a)] +
                       mesh.positions[static_cast<std::size_t>(b)]) * 0.5);
            edgeMidpoint[key] = index;
            if (face.uvs.size() == face.vertices.size()) {
                const std::size_t n = face.uvs.size();
                edgeMidpointUv[key] =
                    (face.uvs[corner] + face.uvs[(corner + 1) % n]) * 0.5;
            }
            return index;
        };
        for (int fi : active) {
            const Face& face = mesh.faces[static_cast<std::size_t>(fi)];
            for (std::size_t c = 0; c < face.vertices.size(); ++c) {
                midpointFor(fi, c);
            }
        }
        std::vector<Face> originalFaces = mesh.faces;
        std::vector<Face> rebuilt;
        FaceSet nextActive;
        for (std::size_t fi = 0; fi < originalFaces.size(); ++fi) {
            const Face& face = originalFaces[fi];
            const bool selected = active.count(static_cast<int>(fi)) != 0;
            if (!selected) {
                Face copy = face;
                const bool keepUvs = copy.uvs.size() == copy.vertices.size();
                const std::size_t n = copy.vertices.size();
                std::vector<int> newVerts;
                std::vector<Vec2> newUvs;
                for (std::size_t c = 0; c < n; ++c) {
                    newVerts.push_back(copy.vertices[c]);
                    if (keepUvs) newUvs.push_back(copy.uvs[c]);
                    const Edge key =
                        canonicalEdge(copy.vertices[c], copy.vertices[(c + 1) % n]);
                    auto mid = edgeMidpoint.find(key);
                    if (mid != edgeMidpoint.end()) {
                        newVerts.push_back(mid->second);
                        if (keepUvs) newUvs.push_back(edgeMidpointUv[key]);
                    }
                }
                copy.vertices = std::move(newVerts);
                if (keepUvs) copy.uvs = std::move(newUvs);
                else copy.uvs.clear();
                rebuilt.push_back(std::move(copy));
                continue;
            }
            const std::size_t n = face.vertices.size();
            const bool hasUvs = face.uvs.size() == n;
            Vec3 center{};
            for (int vi : face.vertices) {
                center += mesh.positions[static_cast<std::size_t>(vi)];
            }
            center = center / static_cast<double>(n);
            const int centerIndex = addVertex(mesh, center);
            Vec2 centerUv{};
            if (hasUvs) {
                for (const Vec2& uv : face.uvs) centerUv += uv;
                centerUv = centerUv / static_cast<double>(n);
            }
            std::vector<int> mids(n);
            std::vector<Vec2> midUvs(n);
            for (std::size_t c = 0; c < n; ++c) {
                mids[c] = midpointFor(static_cast<int>(fi), c);
                const Edge key =
                    canonicalEdge(face.vertices[c], face.vertices[(c + 1) % n]);
                midUvs[c] = edgeMidpointUv[key];
            }
            for (std::size_t c = 0; c < n; ++c) {
                const std::size_t prev = (c + n - 1) % n;
                Face quad;
                quad.vertices = {face.vertices[c], mids[c], centerIndex, mids[prev]};
                if (hasUvs) {
                    quad.uvs = {face.uvs[c], midUvs[c], centerUv, midUvs[prev]};
                }
                quad.material_slot = face.material_slot;
                quad.smooth = face.smooth;
                nextActive.insert(static_cast<int>(rebuilt.size()));
                rebuilt.push_back(std::move(quad));
            }
        }
        mesh.faces = std::move(rebuilt);
        active = nextActive;
    }
    return true;
}

bool triangulateMesh(Mesh& mesh) {
    std::vector<Face> rebuilt;
    for (const Face& face : mesh.faces) {
        if (face.vertices.size() < 3) continue;
        const std::size_t n = face.vertices.size();
        for (std::size_t i = 1; i + 1 < n; ++i) {
            Face triangle;
            triangle.vertices = {face.vertices[0], face.vertices[i],
                                 face.vertices[i + 1]};
            if (face.uvs.size() == n) {
                triangle.uvs = {face.uvs[0], face.uvs[i], face.uvs[i + 1]};
            }
            triangle.material_slot = face.material_slot;
            triangle.smooth = face.smooth;
            rebuilt.push_back(std::move(triangle));
        }
    }
    mesh.faces = std::move(rebuilt);
    return true;
}

bool triangulateFaces(Mesh& mesh, const FaceSet& faces) {
    for (int fi : faces) {
        if (!validFace(mesh, fi)) return false;
    }
    std::vector<Face> rebuilt;
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        const Face& face = mesh.faces[fi];
        if (faces.count(static_cast<int>(fi)) == 0 || face.vertices.size() <= 3) {
            rebuilt.push_back(face);
            continue;
        }
        const std::size_t n = face.vertices.size();
        for (std::size_t i = 1; i + 1 < n; ++i) {
            Face triangle;
            triangle.vertices = {face.vertices[0], face.vertices[i],
                                 face.vertices[i + 1]};
            if (face.uvs.size() == n) {
                triangle.uvs = {face.uvs[0], face.uvs[i], face.uvs[i + 1]};
            }
            triangle.material_slot = face.material_slot;
            triangle.smooth = face.smooth;
            rebuilt.push_back(std::move(triangle));
        }
    }
    mesh.faces = std::move(rebuilt);
    return true;
}

bool flipFaces(Mesh& mesh, const FaceSet* faces) {
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        if (faces != nullptr && faces->count(static_cast<int>(fi)) == 0) continue;
        reverseFace(mesh.faces[fi]);
    }
    return true;
}

bool recalcNormals(Mesh& mesh) {
    if (mesh.faces.empty()) return true;
    const auto edgeFaces = buildEdgeFaces(mesh);
    std::vector<bool> visited(mesh.faces.size(), false);
    for (std::size_t start = 0; start < mesh.faces.size(); ++start) {
        if (visited[start]) continue;
        std::vector<int> component;
        std::queue<int> queue;
        visited[start] = true;
        queue.push(static_cast<int>(start));
        while (!queue.empty()) {
            const int current = queue.front();
            queue.pop();
            component.push_back(current);
            const Face& face = mesh.faces[static_cast<std::size_t>(current)];
            for (std::size_t i = 0; i < face.vertices.size(); ++i) {
                const int a = face.vertices[i];
                const int b = face.vertices[(i + 1) % face.vertices.size()];
                auto found = edgeFaces.find(canonicalEdge(a, b));
                if (found == edgeFaces.end()) continue;
                for (int neighbour : found->second) {
                    if (visited[static_cast<std::size_t>(neighbour)]) continue;
                    const Face& other = mesh.faces[static_cast<std::size_t>(neighbour)];
                    bool sameDirection = false;
                    for (std::size_t j = 0; j < other.vertices.size(); ++j) {
                        if (other.vertices[j] == a &&
                            other.vertices[(j + 1) % other.vertices.size()] == b) {
                            sameDirection = true;
                            break;
                        }
                    }
                    if (sameDirection) reverseFace(mesh.faces[static_cast<std::size_t>(neighbour)]);
                    visited[static_cast<std::size_t>(neighbour)] = true;
                    queue.push(neighbour);
                }
            }
        }
        bool closed = true;
        for (int fi : component) {
            const Face& face = mesh.faces[static_cast<std::size_t>(fi)];
            for (std::size_t i = 0; i < face.vertices.size(); ++i) {
                const Edge key = canonicalEdge(face.vertices[i],
                                               face.vertices[(i + 1) % face.vertices.size()]);
                const auto found = edgeFaces.find(key);
                if (found == edgeFaces.end() || found->second.size() != 2) {
                    closed = false;
                    break;
                }
            }
            if (!closed) break;
        }
        if (closed) {
            double volume = 0.0;
            for (int fi : component) {
                const Face& face = mesh.faces[static_cast<std::size_t>(fi)];
                const std::vector<int> tris = triangulateFaceIndices(face);
                for (std::size_t i = 0; i + 2 < tris.size(); i += 3) {
                    const Vec3& p0 = mesh.positions[static_cast<std::size_t>(tris[i])];
                    const Vec3& p1 = mesh.positions[static_cast<std::size_t>(tris[i + 1])];
                    const Vec3& p2 = mesh.positions[static_cast<std::size_t>(tris[i + 2])];
                    volume += p0.dot(p1.cross(p2));
                }
            }
            if (volume < 0.0) {
                for (int fi : component) reverseFace(mesh.faces[static_cast<std::size_t>(fi)]);
            }
        }
    }
    return true;
}

bool appendMesh(Mesh& destination, const Mesh& source) {
    ensureDefaultMaterial(destination);
    if (source.faces.empty() && source.positions.empty()) return true;
    std::map<int, int> materialMap;
    for (std::size_t i = 0; i < source.materials.size(); ++i) {
        int target = findMaterial(destination, source.materials[i].name);
        if (target < 0) target = addMaterial(destination, source.materials[i]);
        materialMap[static_cast<int>(i)] = target;
    }
    const int vertexOffset = static_cast<int>(destination.positions.size());
    destination.positions.insert(destination.positions.end(), source.positions.begin(),
                                 source.positions.end());
    for (const Face& face : source.faces) {
        Face copy = face;
        for (int& vi : copy.vertices) vi += vertexOffset;
        auto found = materialMap.find(copy.material_slot);
        copy.material_slot = found == materialMap.end() ? 0 : found->second;
        destination.faces.push_back(std::move(copy));
    }
    for (const Edge& seam : source.seams) {
        destination.seams.insert(
            {seam.first + vertexOffset, seam.second + vertexOffset});
    }
    return true;
}

Mesh joinMeshes(const std::vector<Mesh>& meshes) {
    Mesh result;
    ensureDefaultMaterial(result);
    for (const Mesh& mesh : meshes) appendMesh(result, mesh);
    return result;
}

std::vector<Mesh> separateByLooseParts(const Mesh& mesh) {
    std::vector<Mesh> result;
    std::vector<bool> visited(mesh.faces.size(), false);
    const auto edgeFaces = buildEdgeFaces(mesh);
    for (std::size_t start = 0; start < mesh.faces.size(); ++start) {
        if (visited[start]) continue;
        std::vector<int> component;
        std::queue<int> queue;
        visited[start] = true;
        queue.push(static_cast<int>(start));
        while (!queue.empty()) {
            const int current = queue.front();
            queue.pop();
            component.push_back(current);
            const Face& face = mesh.faces[static_cast<std::size_t>(current)];
            for (std::size_t i = 0; i < face.vertices.size(); ++i) {
                const Edge key = canonicalEdge(
                    face.vertices[i], face.vertices[(i + 1) % face.vertices.size()]);
                const auto found = edgeFaces.find(key);
                if (found == edgeFaces.end()) continue;
                for (int neighbour : found->second) {
                    if (!visited[static_cast<std::size_t>(neighbour)]) {
                        visited[static_cast<std::size_t>(neighbour)] = true;
                        queue.push(neighbour);
                    }
                }
            }
        }
        result.push_back(extractFaces(mesh, component));
    }
    return result;
}

std::vector<Mesh> separateByMaterial(const Mesh& mesh) {
    std::map<int, std::vector<int>> groups;
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        groups[mesh.faces[fi].material_slot].push_back(static_cast<int>(fi));
    }
    std::vector<Mesh> result;
    for (const auto& group : groups) {
        Mesh part = extractFaces(mesh, group.second);
        if (part.materials.empty()) ensureDefaultMaterial(part);
        const int sourceSlot = group.first;
        if (sourceSlot >= 0 &&
            static_cast<std::size_t>(sourceSlot) < mesh.materials.size()) {
            part.materials = {mesh.materials[static_cast<std::size_t>(sourceSlot)]};
            for (Face& face : part.faces) face.material_slot = 0;
        }
        result.push_back(std::move(part));
    }
    return result;
}

// --- UV operations -----------------------------------------------------------

void planarProjectUV(Mesh& mesh, char axis, double scale, const Vec2& offset) {
    const char a = normalizeAxis(axis);
    for (Face& face : mesh.faces) {
        face.uvs.resize(face.vertices.size());
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            const Vec3& p = mesh.positions[static_cast<std::size_t>(face.vertices[i])];
            Vec2 uv{};
            if (a == 'x') uv = {p.y, p.z};
            if (a == 'y') uv = {p.x, p.z};
            if (a == 'z') uv = {p.x, p.y};
            face.uvs[i] = uv * scale + offset;
        }
    }
}

void boxProjectUV(Mesh& mesh, double scale, const Vec2& offset) {
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        Face& face = mesh.faces[fi];
        const Vec3 normal = faceNormal(mesh, static_cast<int>(fi));
        const double ax = std::fabs(normal.x);
        const double ay = std::fabs(normal.y);
        const double az = std::fabs(normal.z);
        char axis = 'z';
        if (ax >= ay && ax >= az) axis = 'x';
        if (ay >= ax && ay >= az) axis = 'y';
        face.uvs.resize(face.vertices.size());
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            const Vec3& p = mesh.positions[static_cast<std::size_t>(face.vertices[i])];
            Vec2 uv{};
            if (axis == 'x') uv = {p.y, p.z};
            if (axis == 'y') uv = {p.x, p.z};
            if (axis == 'z') uv = {p.x, p.y};
            face.uvs[i] = uv * scale + offset;
        }
    }
}

void scaleUVs(Mesh& mesh, const Vec2& scale) {
    for (Face& face : mesh.faces) {
        for (Vec2& uv : face.uvs) {
            uv.x *= scale.x;
            uv.y *= scale.y;
        }
    }
}

void offsetUVs(Mesh& mesh, const Vec2& offset) {
    for (Face& face : mesh.faces) {
        for (Vec2& uv : face.uvs) uv += offset;
    }
}

void markSeam(Mesh& mesh, int a, int b) {
    mesh.seams.insert(canonicalEdge(a, b));
}

UvMetrics computeUvMetrics(const Mesh& mesh) {
    UvMetrics metrics;
    double densitySum = 0.0;
    double densityWeight = 0.0;
    double minDensity = 0.0;
    double maxDensity = 0.0;
    bool hasDensity = false;
    double totalUvArea = 0.0;
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        const Face& face = mesh.faces[fi];
        if (face.vertices.size() < 3 || face.uvs.size() != face.vertices.size()) continue;
        bool outOfRange = false;
        for (const Vec2& uv : face.uvs) {
            if (uv.x < -1e-9 || uv.x > 1.0 + 1e-9 || uv.y < -1e-9 ||
                uv.y > 1.0 + 1e-9) {
                outOfRange = true;
            }
        }
        if (outOfRange) ++metrics.out_of_range_faces;
        const Vec3 centroid = faceCentroid(mesh, static_cast<int>(fi));
        Vec2 uvCentroid{};
        for (const Vec2& uv : face.uvs) uvCentroid += uv;
        uvCentroid = uvCentroid / static_cast<double>(face.uvs.size());
        const std::size_t n = face.vertices.size();
        for (std::size_t i = 0; i < n; ++i) {
            const Vec3& p0 = mesh.positions[static_cast<std::size_t>(face.vertices[i])];
            const Vec3& p1 =
                mesh.positions[static_cast<std::size_t>(face.vertices[(i + 1) % n])];
            const double worldArea = (p0 - centroid).cross(p1 - centroid).length() * 0.5;
            const Vec2& t0 = face.uvs[i];
            const Vec2& t1 = face.uvs[(i + 1) % n];
            const double uvArea =
                std::fabs((t0.x - uvCentroid.x) * (t1.y - uvCentroid.y) -
                          (t0.y - uvCentroid.y) * (t1.x - uvCentroid.x)) * 0.5;
            totalUvArea += uvArea;
            if (worldArea > 1e-12 && uvArea > 0.0) {
                const double density = std::sqrt(uvArea / worldArea);
                densitySum += density * worldArea;
                densityWeight += worldArea;
                if (!hasDensity) {
                    minDensity = density;
                    maxDensity = density;
                    hasDensity = true;
                } else {
                    minDensity = std::min(minDensity, density);
                    maxDensity = std::max(maxDensity, density);
                }
            }
        }
    }
    metrics.uv_coverage = totalUvArea;
    if (densityWeight > 0.0) metrics.average_texel_density = densitySum / densityWeight;
    metrics.min_texel_density = hasDensity ? minDensity : 0.0;
    metrics.max_texel_density = hasDensity ? maxDensity : 0.0;
    return metrics;
}

}  // namespace hypr3d::MeshKernel
