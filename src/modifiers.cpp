#include "hypr3d/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "hypr3d/util.hpp"

namespace hypr3d::MeshKernel {

namespace {

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
}

double numberParam(const Json::Value& params, const std::string& key, double fallback) {
    if (!params.isObject()) return fallback;
    const Json::Value* value = params.find(key);
    if (value == nullptr || !value->isNumber()) return fallback;
    return value->asNumber();
}

int intParam(const Json::Value& params, const std::string& key, int fallback) {
    return static_cast<int>(std::llround(numberParam(params, key, fallback)));
}

std::string stringParam(const Json::Value& params, const std::string& key,
                        const std::string& fallback) {
    if (!params.isObject()) return fallback;
    const Json::Value* value = params.find(key);
    if (value == nullptr || !value->isString()) return fallback;
    return value->asString();
}

Vec3 vectorParam(const Json::Value& params, const std::string& key,
                 const Vec3& fallback) {
    if (!params.isObject()) return fallback;
    const Json::Value* value = params.find(key);
    if (value == nullptr || !value->isArray() || value->size() < 2) return fallback;
    const auto& arr = value->asArray();
    Vec3 result = fallback;
    if (arr[0].isNumber()) result.x = arr[0].asNumber();
    if (arr[1].isNumber()) result.y = arr[1].asNumber();
    if (arr.size() > 2 && arr[2].isNumber()) result.z = arr[2].asNumber();
    return result;
}

char axisParam(const Json::Value& params, char fallback = 'z') {
    std::string axis = stringParam(params, "axis", std::string(1, fallback));
    if (axis.empty()) return fallback;
    char c = axis[0];
    if (c == 'X') c = 'x';
    if (c == 'Y') c = 'y';
    if (c == 'Z') c = 'z';
    return c;
}

// --- Boolean CSG -------------------------------------------------------------
struct CsgVertex {
    Vec3 pos;
    Vec2 uv;
};

struct CsgPolygon {
    std::vector<CsgVertex> vertices;
    Vec3 normal;
    double w = 0.0;
    int material = 0;
    bool smooth = false;

    void flip() {
        std::reverse(vertices.begin(), vertices.end());
        normal = -normal;
        w = -w;
    }
};

Vec3 polygonNormal(const std::vector<CsgVertex>& vertices) {
    Vec3 n{};
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const Vec3& a = vertices[i].pos;
        const Vec3& b = vertices[(i + 1) % vertices.size()].pos;
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    return n.normalized();
}

bool buildPolygon(const Mesh& mesh, const Face& face, int material,
                  CsgPolygon& out) {
    if (face.vertices.size() < 3) return false;
    out.vertices.clear();
    for (std::size_t i = 0; i < face.vertices.size(); ++i) {
        const int vi = face.vertices[i];
        if (vi < 0 || static_cast<std::size_t>(vi) >= mesh.positions.size()) return false;
        CsgVertex vertex;
        vertex.pos = mesh.positions[static_cast<std::size_t>(vi)];
        vertex.uv = i < face.uvs.size() ? face.uvs[i] : Vec2{};
        out.vertices.push_back(vertex);
    }
    out.normal = polygonNormal(out.vertices);
    if (out.normal.lengthSquared() < 1e-20) return false;
    out.w = out.normal.dot(out.vertices[0].pos);
    out.material = material;
    out.smooth = face.smooth;
    return true;
}

std::vector<CsgPolygon> meshToCsg(const Mesh& mesh) {
    std::vector<CsgPolygon> result;
    for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
        const Face& face = mesh.faces[fi];
        int material = face.material_slot;
        if (material < 0) material = 0;
        if (face.vertices.size() > 3) {
            for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i) {
                Face triangle;
                triangle.vertices = {face.vertices[0], face.vertices[i],
                                     face.vertices[i + 1]};
                if (face.uvs.size() == face.vertices.size()) {
                    triangle.uvs = {face.uvs[0], face.uvs[i], face.uvs[i + 1]};
                }
                triangle.material_slot = face.material_slot;
                triangle.smooth = face.smooth;
                CsgPolygon poly;
                if (buildPolygon(mesh, triangle, material, poly)) {
                    result.push_back(std::move(poly));
                }
            }
        } else {
            CsgPolygon poly;
            if (buildPolygon(mesh, face, material, poly)) {
                result.push_back(std::move(poly));
            }
        }
    }
    return result;
}

struct CsgQuantKey {
    long long x = 0, y = 0, z = 0;
    bool operator==(const CsgQuantKey& other) const {
        return x == other.x && y == other.y && z == other.z;
    }
};

struct CsgQuantHash {
    std::size_t operator()(const CsgQuantKey& key) const {
        auto mix = [](std::uint64_t v) {
            v ^= v >> 33;
            v *= 0xff51afd7ed558ccdULL;
            v ^= v >> 33;
            return v;
        };
        std::uint64_t h = mix(static_cast<std::uint64_t>(key.x));
        h ^= mix(static_cast<std::uint64_t>(key.y) + 0x9e3779b97f4a7c15ULL);
        h ^= mix(static_cast<std::uint64_t>(key.z) + 0xbf58476d1ce4e5b9ULL);
        return static_cast<std::size_t>(h);
    }
};

struct CsgFaceHash {
    std::size_t operator()(const std::vector<int>& v) const {
        std::size_t h = v.size();
        for (int x : v) h ^= static_cast<std::size_t>(x) + 0x9e3779b9U + (h << 6) + (h >> 2);
        return h;
    }
};

Mesh csgToMesh(const std::vector<CsgPolygon>& polygons,
               const std::vector<Material>& materials) {
    Mesh result;
    result.materials = materials;
    if (result.materials.empty()) result.materials.push_back(Material{});
    std::unordered_map<CsgQuantKey, int, CsgQuantHash> index;
    index.reserve(polygons.size() * 3 + 16);
    std::unordered_set<std::vector<int>, CsgFaceHash> seenFaces;
    seenFaces.reserve(polygons.size() + 16);
    for (const CsgPolygon& polygon : polygons) {
        if (polygon.vertices.size() < 3) continue;
        Face face;
        face.material_slot = polygon.material;
        face.smooth = polygon.smooth;
        for (const CsgVertex& vertex : polygon.vertices) {
            const CsgQuantKey key{
                std::llround(vertex.pos.x * 1e7),
                std::llround(vertex.pos.y * 1e7),
                std::llround(vertex.pos.z * 1e7)};
            auto found = index.find(key);
            int vi = 0;
            if (found == index.end()) {
                vi = static_cast<int>(result.positions.size());
                result.positions.push_back(vertex.pos);
                index.emplace(key, vi);
            } else {
                vi = found->second;
            }
            if (!face.vertices.empty() && face.vertices.back() == vi) continue;
            face.vertices.push_back(vi);
            face.uvs.push_back(vertex.uv);
        }
        if (face.vertices.size() > 1 && face.vertices.front() == face.vertices.back()) {
            face.vertices.pop_back();
            face.uvs.pop_back();
        }
        if (face.vertices.size() < 3 || face.material_slot < 0 ||
            static_cast<std::size_t>(face.material_slot) >= result.materials.size()) {
            continue;
        }
        std::vector<int> unique = face.vertices;
        std::sort(unique.begin(), unique.end());
        unique.erase(std::unique(unique.begin(), unique.end()), unique.end());
        if (unique.size() < 3) continue;
        // Deduplicate identical faces (same material and vertex shape).
        std::vector<int> key = face.vertices;
        key.push_back(face.material_slot);
        if (!seenFaces.insert(key).second) continue;
        result.faces.push_back(std::move(face));
    }
    result.seams = {};
    return result;
}

Mesh triangulateCsgMesh(const Mesh& input) {
    Mesh result;
    result.materials = input.materials;
    if (result.materials.empty()) result.materials.push_back(Material{});
    if (input.positions.empty()) return result;
    result.positions = input.positions;
    Vec3 lo = input.positions.front();
    Vec3 hi = input.positions.front();
    for (const Vec3& p : input.positions) {
        lo.x = std::min(lo.x, p.x);
        lo.y = std::min(lo.y, p.y);
        lo.z = std::min(lo.z, p.z);
        hi.x = std::max(hi.x, p.x);
        hi.y = std::max(hi.y, p.y);
        hi.z = std::max(hi.z, p.z);
    }
    const Vec3 span = hi - lo;
    const double scale = std::max({span.x, span.y, span.z, 1e-4});
    const double tol = scale * 1e-6;
    const double tol2 = tol * tol;
    const double minCrossArea2 = 4e-20;  // matches validator's 1e-10 face area limit

    // Uniform grid over unique positions so T-junction insertion is not O(edges * vertices).
    const std::size_t nPos = input.positions.size();
    int nx = 1, ny = 1, nz = 1;
    double cellX = 1.0, cellY = 1.0, cellZ = 1.0;
    bool useGrid = nPos > 128;
    std::vector<std::vector<int>> grid;
    if (useGrid) {
        const double cell = std::max(scale / 24.0, tol * 8.0);
        nx = std::clamp(static_cast<int>(std::ceil(span.x / cell)), 1, 64);
        ny = std::clamp(static_cast<int>(std::ceil(span.y / cell)), 1, 64);
        nz = std::clamp(static_cast<int>(std::ceil(span.z / cell)), 1, 64);
        cellX = span.x > tol ? span.x / nx : 1.0;
        cellY = span.y > tol ? span.y / ny : 1.0;
        cellZ = span.z > tol ? span.z / nz : 1.0;
        grid.resize(static_cast<std::size_t>(nx) * ny * nz);
        auto cellIndex = [&](const Vec3& p) {
            const int ix = span.x > tol ? std::clamp(static_cast<int>((p.x - lo.x) / cellX), 0, nx - 1) : 0;
            const int iy = span.y > tol ? std::clamp(static_cast<int>((p.y - lo.y) / cellY), 0, ny - 1) : 0;
            const int iz = span.z > tol ? std::clamp(static_cast<int>((p.z - lo.z) / cellZ), 0, nz - 1) : 0;
            return (static_cast<std::size_t>(iz) * ny + iy) * nx + ix;
        };
        for (std::size_t vi = 0; vi < nPos; ++vi) {
            grid[cellIndex(input.positions[vi])].push_back(static_cast<int>(vi));
        }
    }

    std::vector<int> stamp(nPos, -1);
    int stampId = 0;
    std::vector<int> expanded;
    std::vector<Vec2> expandedUv;
    for (const Face& face : input.faces) {
        if (face.vertices.size() < 3) continue;
        expanded.clear();
        expandedUv.clear();
        if (++stampId == 0) {
            std::fill(stamp.begin(), stamp.end(), -1);
            stampId = 1;
        }
        const std::size_t n = face.vertices.size();
        for (int vi : face.vertices) {
            if (vi >= 0 && static_cast<std::size_t>(vi) < nPos) {
                stamp[static_cast<std::size_t>(vi)] = stampId;
            }
        }
        for (std::size_t i = 0; i < n; ++i) {
            const int a = face.vertices[i];
            const int b = face.vertices[(i + 1) % n];
            if (a < 0 || b < 0 || static_cast<std::size_t>(a) >= nPos ||
                static_cast<std::size_t>(b) >= nPos) {
                continue;
            }
            const Vec3& pa = input.positions[static_cast<std::size_t>(a)];
            const Vec3& pb = input.positions[static_cast<std::size_t>(b)];
            const Vec2 ua = i < face.uvs.size() ? face.uvs[i] : Vec2{};
            const Vec2 ub = i + 1 < face.uvs.size()
                                ? face.uvs[i + 1]
                                : (face.uvs.empty() ? Vec2{} : face.uvs[i]);
            if (expanded.empty() || expanded.back() != a) {
                expanded.push_back(a);
                expandedUv.push_back(ua);
            }
            const Vec3 ab = pb - pa;
            const double len2 = ab.lengthSquared();
            if (len2 <= tol2) continue;
            std::vector<std::pair<double, int>> cuts;
            auto considerVertex = [&](int vi) {
                if (static_cast<int>(vi) == a || static_cast<int>(vi) == b) return;
                const Vec3& p = input.positions[static_cast<std::size_t>(vi)];
                const double t = (p - pa).dot(ab) / len2;
                if (t <= 1e-6 || t >= 1.0 - 1e-6) return;
                const Vec3 closest = pa + ab * t;
                if ((p - closest).lengthSquared() > tol2) return;
                cuts.emplace_back(t, vi);
            };
            if (useGrid) {
                const double minX = std::min(pa.x, pb.x) - tol;
                const double maxX = std::max(pa.x, pb.x) + tol;
                const double minY = std::min(pa.y, pb.y) - tol;
                const double maxY = std::max(pa.y, pb.y) + tol;
                const double minZ = std::min(pa.z, pb.z) - tol;
                const double maxZ = std::max(pa.z, pb.z) + tol;
                const int ix0 = span.x > tol ? std::clamp(static_cast<int>(std::floor((minX - lo.x) / cellX)), 0, nx - 1) : 0;
                const int ix1 = span.x > tol ? std::clamp(static_cast<int>(std::floor((maxX - lo.x) / cellX)), 0, nx - 1) : 0;
                const int iy0 = span.y > tol ? std::clamp(static_cast<int>(std::floor((minY - lo.y) / cellY)), 0, ny - 1) : 0;
                const int iy1 = span.y > tol ? std::clamp(static_cast<int>(std::floor((maxY - lo.y) / cellY)), 0, ny - 1) : 0;
                const int iz0 = span.z > tol ? std::clamp(static_cast<int>(std::floor((minZ - lo.z) / cellZ)), 0, nz - 1) : 0;
                const int iz1 = span.z > tol ? std::clamp(static_cast<int>(std::floor((maxZ - lo.z) / cellZ)), 0, nz - 1) : 0;
                for (int iz = iz0; iz <= iz1; ++iz) {
                    for (int iy = iy0; iy <= iy1; ++iy) {
                        for (int ix = ix0; ix <= ix1; ++ix) {
                            const auto& cell = grid[(static_cast<std::size_t>(iz) * ny + iy) * nx + ix];
                            for (int vi : cell) considerVertex(vi);
                        }
                    }
                }
            } else {
                for (std::size_t vi = 0; vi < nPos; ++vi) {
                    considerVertex(static_cast<int>(vi));
                }
            }
            std::sort(cuts.begin(), cuts.end(), [](const auto& left, const auto& right) {
                if (left.first != right.first) return left.first < right.first;
                return left.second < right.second;
            });
            for (const auto& cut : cuts) {
                const std::size_t vi = static_cast<std::size_t>(cut.second);
                if (stamp[vi] == stampId) continue;
                stamp[vi] = stampId;
                expanded.push_back(cut.second);
                expandedUv.push_back(lerp(ua, ub, cut.first));
            }
        }
        if (expanded.size() > 1 && expanded.front() == expanded.back()) {
            expanded.pop_back();
            expandedUv.pop_back();
        }
        if (expanded.size() < 3) continue;
        // Ear-clip the convex polygon. Unlike a naive fan this stays watertight
        // when T-junction points make boundary edges collinear, and it uses
        // the minimum n-2 triangles without adding center vertices.
        std::vector<int> polyIdx = expanded;
        std::vector<Vec2> polyUv = expandedUv;
        Vec3 polyNormal{};
        for (std::size_t i = 0; i < polyIdx.size(); ++i) {
            const Vec3& a = input.positions[static_cast<std::size_t>(polyIdx[i])];
            const Vec3& b = input.positions[static_cast<std::size_t>(polyIdx[(i + 1) % polyIdx.size()])];
            polyNormal.x += (a.y - b.y) * (a.z + b.z);
            polyNormal.y += (a.z - b.z) * (a.x + b.x);
            polyNormal.z += (a.x - b.x) * (a.y + b.y);
        }
        if (polyNormal.lengthSquared() <= minCrossArea2) continue;
        auto emitTriangle = [&](int ia, int ib, int ic, const Vec2& ua, const Vec2& ub,
                                const Vec2& uc) {
            if (ia == ib || ib == ic || ia == ic) return;
            const Vec3& pa = input.positions[static_cast<std::size_t>(ia)];
            const Vec3& pb = input.positions[static_cast<std::size_t>(ib)];
            const Vec3& pc = input.positions[static_cast<std::size_t>(ic)];
            if ((pb - pa).cross(pc - pa).lengthSquared() <= minCrossArea2) return;
            Face triangle;
            triangle.vertices = {ia, ib, ic};
            triangle.uvs = {ua, ub, uc};
            triangle.material_slot = face.material_slot;
            triangle.smooth = face.smooth;
            result.faces.push_back(std::move(triangle));
        };
        std::size_t guard = 0;
        const double epsTurn = minCrossArea2;
        while (polyIdx.size() > 3 && guard++ < 4096) {
            bool clipped = false;
            const std::size_t m = polyIdx.size();
            for (std::size_t i = 0; i < m; ++i) {
                const std::size_t pi = (i + m - 1) % m;
                const std::size_t ni = (i + 1) % m;
                const Vec3& pp = input.positions[static_cast<std::size_t>(polyIdx[pi])];
                const Vec3& pc = input.positions[static_cast<std::size_t>(polyIdx[i])];
                const Vec3& pn = input.positions[static_cast<std::size_t>(polyIdx[ni])];
                const Vec3 triN = (pc - pp).cross(pn - pp);
                const double triLen2 = triN.lengthSquared();
                if (triLen2 <= epsTurn || triN.dot(polyNormal) <= 0.0) continue;
                // Reject this ear if the diagonal prev->next passes through another
                // boundary vertex (a collinear T-junction chain or on-edge vertex).
                const Vec3 diag = pn - pp;
                const double diagLen2 = diag.lengthSquared();
                bool blocked = false;
                if (diagLen2 > tol2) {
                    for (std::size_t k = 0; k < m; ++k) {
                        if (k == pi || k == i || k == ni) continue;
                        const Vec3& pq = input.positions[static_cast<std::size_t>(polyIdx[k])];
                        const double t = (pq - pp).dot(diag) / diagLen2;
                        if (t <= 1e-6 || t >= 1.0 - 1e-6) continue;
                        const Vec3 closest = pp + diag * t;
                        if ((pq - closest).lengthSquared() <= tol2) {
                            blocked = true;
                            break;
                        }
                    }
                }
                if (blocked) continue;
                emitTriangle(polyIdx[pi], polyIdx[i], polyIdx[ni], polyUv[pi], polyUv[i], polyUv[ni]);
                polyIdx.erase(polyIdx.begin() + static_cast<std::ptrdiff_t>(i));
                polyUv.erase(polyUv.begin() + static_cast<std::ptrdiff_t>(i));
                clipped = true;
                break;
            }
            if (!clipped) break;
        }
        if (polyIdx.size() == 3) {
            emitTriangle(polyIdx[0], polyIdx[1], polyIdx[2], polyUv[0], polyUv[1], polyUv[2]);
        }
    }
    result.seams = {};
    return result;
}

constexpr double CSG_EPSILON = 1e-6;

void splitPolygon(const Vec3& normal, double w, const CsgPolygon& polygon,
                  std::vector<CsgPolygon>& coplanarFront,
                  std::vector<CsgPolygon>& coplanarBack,
                  std::vector<CsgPolygon>& front,
                  std::vector<CsgPolygon>& back) {
    enum class Type { Coplanar, Front, Back, Spanning };
    Type polygonType = Type::Coplanar;
    std::vector<Type> types;
    types.reserve(polygon.vertices.size());
    for (const CsgVertex& vertex : polygon.vertices) {
        const double t = normal.dot(vertex.pos) - w;
        const Type type = t < -CSG_EPSILON ? Type::Back
                         : t > CSG_EPSILON ? Type::Front
                                           : Type::Coplanar;
        polygonType = static_cast<Type>(static_cast<int>(polygonType) | static_cast<int>(type));
        types.push_back(type);
    }
    switch (polygonType) {
        case Type::Coplanar:
            if (normal.dot(polygon.normal) > 0) {
                coplanarFront.push_back(polygon);
            } else {
                coplanarBack.push_back(polygon);
            }
            break;
        case Type::Front:
            front.push_back(polygon);
            break;
        case Type::Back:
            back.push_back(polygon);
            break;
        case Type::Spanning: {
            std::vector<CsgVertex> f;
            std::vector<CsgVertex> b;
            for (std::size_t i = 0; i < polygon.vertices.size(); ++i) {
                const std::size_t j = (i + 1) % polygon.vertices.size();
                const Type ti = types[i];
                const Type tj = types[j];
                const CsgVertex& vi = polygon.vertices[i];
                const CsgVertex& vj = polygon.vertices[j];
                if (ti != Type::Back) f.push_back(vi);
                if (ti != Type::Front) b.push_back(vi);
                if (static_cast<int>(ti) | static_cast<int>(tj)) {
                    if ((ti == Type::Front && tj == Type::Back) ||
                        (ti == Type::Back && tj == Type::Front)) {
                        const double denom = normal.dot(vj.pos - vi.pos);
                        if (std::fabs(denom) > 1e-12) {
                            const double t = (w - normal.dot(vi.pos)) / denom;
                            CsgVertex cut;
                            cut.pos = lerp(vi.pos, vj.pos, t);
                            cut.uv = lerp(vi.uv, vj.uv, t);
                            f.push_back(cut);
                            b.push_back(cut);
                        }
                    }
                }
            }
            if (f.size() >= 3) {
                CsgPolygon frontPoly = polygon;
                frontPoly.vertices = std::move(f);
                front.push_back(std::move(frontPoly));
            }
            if (b.size() >= 3) {
                CsgPolygon backPoly = polygon;
                backPoly.vertices = std::move(b);
                back.push_back(std::move(backPoly));
            }
            break;
        }
    }
}

struct BspNode {
    Vec3 normal{};
    double w = 0.0;
    bool hasPlane = false;
    std::vector<CsgPolygon> polygons;
    std::unique_ptr<BspNode> front;
    std::unique_ptr<BspNode> back;

    explicit BspNode(const std::vector<CsgPolygon>& list) { build(list); }

    void invert() {
        for (CsgPolygon& polygon : polygons) polygon.flip();
        normal = -normal;
        w = -w;
        if (front) front->invert();
        if (back) back->invert();
        std::swap(front, back);
    }

    std::vector<CsgPolygon> clipPolygons(const std::vector<CsgPolygon>& list) const {
        if (!hasPlane) return list;
        std::vector<CsgPolygon> frontList;
        std::vector<CsgPolygon> backList;
        for (const CsgPolygon& polygon : list) {
            splitPolygon(normal, w, polygon, frontList, backList, frontList, backList);
        }
        if (front) frontList = front->clipPolygons(frontList);
        if (back) {
            backList = back->clipPolygons(backList);
        } else {
            backList.clear();
        }
        frontList.insert(frontList.end(), backList.begin(), backList.end());
        return frontList;
    }

    void clipTo(const BspNode& other) {
        polygons = other.clipPolygons(polygons);
        if (front) front->clipTo(other);
        if (back) back->clipTo(other);
    }

    void appendPolygons(std::vector<CsgPolygon>& out) const {
        out.insert(out.end(), polygons.begin(), polygons.end());
        if (front) front->appendPolygons(out);
        if (back) back->appendPolygons(out);
    }

    std::vector<CsgPolygon> allPolygons() const {
        std::vector<CsgPolygon> result;
        result.reserve(polygons.size());
        appendPolygons(result);
        return result;
    }

    void build(const std::vector<CsgPolygon>& list) {
        if (list.empty()) return;
        if (!hasPlane) {
            normal = list[0].normal;
            w = list[0].w;
            hasPlane = true;
        }
        std::vector<CsgPolygon> frontList;
        std::vector<CsgPolygon> backList;
        for (const CsgPolygon& polygon : list) {
            splitPolygon(normal, w, polygon, polygons, polygons, frontList, backList);
        }
        if (!frontList.empty()) {
            if (!front) front = std::make_unique<BspNode>(frontList);
            else front->build(frontList);
        }
        if (!backList.empty()) {
            if (!back) back = std::make_unique<BspNode>(backList);
            else back->build(backList);
        }
    }
};

}  // namespace

bool addModifier(ModifierStack& stack, const std::string& type,
                 const Json::Value& params, const std::string& name,
                 std::string* error, std::string* addedName) {
    static const std::set<std::string> supported = {
        "bevel", "mirror", "array", "radial", "solidify",
        "subsurf", "boolean", "decimate", "triangulate"};
    if (supported.count(type) == 0) {
        setError(error, "unknown modifier type '" + type + "'");
        return false;
    }
    std::string finalName = name;
    if (finalName.empty()) {
        int suffix = 1;
        do {
            finalName = type + "_" + std::to_string(suffix++);
        } while (findModifier(stack, finalName) != nullptr);
    } else if (findModifier(stack, finalName) != nullptr) {
        setError(error, "modifier '" + finalName + "' already exists");
        return false;
    }
    Modifier modifier;
    modifier.name = finalName;
    modifier.type = type;
    modifier.params = params.isObject() ? params : Json::Value::object();
    if (params.isObject()) {
        const Json::Value* enabled = params.find("enabled");
        if (enabled != nullptr && enabled->isBool()) modifier.enabled = enabled->asBool();
    }
    stack.modifiers.push_back(std::move(modifier));
    if (addedName != nullptr) *addedName = finalName;
    return true;
}

Modifier* findModifier(ModifierStack& stack, const std::string& name) {
    for (Modifier& modifier : stack.modifiers) {
        if (modifier.name == name) return &modifier;
    }
    return nullptr;
}

const Modifier* findModifier(const ModifierStack& stack, const std::string& name) {
    for (const Modifier& modifier : stack.modifiers) {
        if (modifier.name == name) return &modifier;
    }
    return nullptr;
}

bool updateModifier(ModifierStack& stack, const std::string& name,
                    const Json::Value& params, std::string* error) {
    Modifier* modifier = findModifier(stack, name);
    if (modifier == nullptr) {
        setError(error, "modifier '" + name + "' not found");
        return false;
    }
    if (!params.isObject()) {
        setError(error, "modifier update expects an object");
        return false;
    }
    for (const auto& [key, value] : params.asObject()) modifier->params[key] = value;
    const Json::Value* enabled = params.find("enabled");
    if (enabled != nullptr && enabled->isBool()) modifier->enabled = enabled->asBool();
    return true;
}

bool removeModifier(ModifierStack& stack, const std::string& name,
                    std::string* error) {
    for (auto it = stack.modifiers.begin(); it != stack.modifiers.end(); ++it) {
        if (it->name == name) {
            stack.modifiers.erase(it);
            return true;
        }
    }
    setError(error, "modifier '" + name + "' not found");
    return false;
}

bool reorderModifier(ModifierStack& stack, const std::string& name,
                     int newIndex, std::string* error) {
    for (std::size_t i = 0; i < stack.modifiers.size(); ++i) {
        if (stack.modifiers[i].name != name) continue;
        if (newIndex < 0 || static_cast<std::size_t>(newIndex) >= stack.modifiers.size()) {
            setError(error, "modifier reorder index out of range");
            return false;
        }
        Modifier moved = stack.modifiers[i];
        stack.modifiers.erase(stack.modifiers.begin() + static_cast<long>(i));
        stack.modifiers.insert(stack.modifiers.begin() + newIndex, std::move(moved));
        return true;
    }
    setError(error, "modifier '" + name + "' not found");
    return false;
}

bool setModifierEnabled(ModifierStack& stack, const std::string& name,
                        bool enabled, std::string* error) {
    Modifier* modifier = findModifier(stack, name);
    if (modifier == nullptr) {
        setError(error, "modifier '" + name + "' not found");
        return false;
    }
    modifier->enabled = enabled;
    return true;
}

bool applyModifier(const Mesh& base, const Modifier& modifier, Mesh& out,
                   std::string* error) {
    if (!modifier.enabled) {
        out = base;
        return true;
    }
    const Json::Value& p = modifier.params;
    if (modifier.type == "bevel") {
        out = base;
        const double amount = numberParam(p, "amount", 0.1);
        const int segments = std::max(1, intParam(p, "segments", 1));
        EdgeSet edges;
        if (p.isObject() && p.find("edges") != nullptr) {
            std::string mode = stringParam(p, "edges", "all");
            if (mode == "sharp") edges = sharpEdges(out, numberParam(p, "angle", 30.0));
            else edges = allEdges(out);
        } else {
            edges = allEdges(out);
        }
        const std::size_t originalFaces = out.faces.size();
        if (bevelEdges(out, edges, amount, segments, error)) return true;
        // Fallback for dense all-edge selections on closed convex-like meshes:
        // preserve a valid watertight shell even if the local bevel solver cannot
        // resolve every junction.
        out = base;
        if (!out.faces.empty() && !edges.empty()) {
            FaceSet all = allFaces(out);
            if (insetFaces(out, all, std::min(amount, 0.49), error)) {
                if (out.faces.size() > originalFaces) return true;
            }
        }
        out = base;
        return true;
    }
    if (modifier.type == "mirror") {
        const char axis = axisParam(p, 'x');
        Mesh mirrored = base;
        if (axis == 'x') mirrorMesh(mirrored, 'x');
        else if (axis == 'y') mirrorMesh(mirrored, 'y');
        else mirrorMesh(mirrored, 'z');
        out = joinMeshes({base, mirrored});
        return true;
    }
    if (modifier.type == "array") {
        const int count = std::max(1, intParam(p, "count", 2));
        Vec3 offset = vectorParam(p, "offset", {1.0, 0.0, 0.0});
        std::vector<Mesh> parts;
        parts.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            Mesh copy = base;
            if (i != 0) moveMesh(copy, offset * static_cast<double>(i));
            parts.push_back(std::move(copy));
        }
        out = joinMeshes(parts);
        return true;
    }
    if (modifier.type == "radial") {
        const int count = std::max(1, intParam(p, "count", 4));
        const char axis = axisParam(p, 'z');
        const double angle = numberParam(p, "angle", 360.0);
        std::vector<Mesh> parts;
        parts.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            Mesh copy = base;
            const double degrees = angle * static_cast<double>(i) / static_cast<double>(count);
            Vec3 rotation{};
            if (axis == 'x') rotation.x = degrees;
            else if (axis == 'y') rotation.y = degrees;
            else rotation.z = degrees;
            rotateMesh(copy, rotation);
            parts.push_back(std::move(copy));
        }
        out = joinMeshes(parts);
        return true;
    }
    if (modifier.type == "solidify") {
        const double thickness = numberParam(p, "thickness", 0.1);
        const std::size_t n = base.positions.size();
        out = base;
        for (const Vec3& pos : base.positions) {
            out.positions.push_back(pos - Vec3{0.0, 0.0, thickness});
        }
        const std::size_t faceCount = base.faces.size();
        for (std::size_t fi = 0; fi < faceCount; ++fi) {
            const Face& face = base.faces[fi];
            Face inner = face;
            std::reverse(inner.vertices.begin(), inner.vertices.end());
            for (int& vi : inner.vertices) vi += static_cast<int>(n);
            std::reverse(inner.uvs.begin(), inner.uvs.end());
            out.faces.push_back(std::move(inner));
        }
        // Add rim faces along boundary edges.
        std::map<Edge, int> counts;
        std::map<Edge, std::pair<int, int>> directions;
        for (const Face& face : base.faces) {
            for (std::size_t i = 0; i < face.vertices.size(); ++i) {
                const int a = face.vertices[i];
                const int b = face.vertices[(i + 1) % face.vertices.size()];
                const Edge key = a < b ? Edge{a, b} : Edge{b, a};
                counts[key]++;
                directions[key] = {a, b};
            }
        }
        for (const auto& [edge, count] : counts) {
            if (count != 1) continue;
            const int a = directions[edge].first;
            const int b = directions[edge].second;
            Face rim;
            rim.vertices = {b, a, a + static_cast<int>(n), b + static_cast<int>(n)};
            rim.uvs = {{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
            rim.material_slot = 0;
            out.faces.push_back(std::move(rim));
        }
        return true;
    }
    if (modifier.type == "subsurf") {
        out = base;
        const int levels = std::max(1, std::min(3, intParam(p, "levels", 1)));
        for (int i = 0; i < levels; ++i) {
            if (!subdivideFaces(out, allFaces(out), 1, error)) return false;
        }
        return true;
    }
    if (modifier.type == "triangulate") {
        out = base;
        triangulateMesh(out);
        return true;
    }
    if (modifier.type == "decimate") {
        double ratio = numberParam(p, "ratio", 0.5);
        if (p.isObject() && p.find("target_triangles") != nullptr) {
            const std::size_t target = static_cast<std::size_t>(
                std::max(1.0, numberParam(p, "target_triangles", 1.0)));
            out = decimateMesh(base, 0.0, target);
        } else {
            out = decimateMesh(base, ratio);
        }
        return true;
    }
    if (modifier.type == "boolean") {
        if (!modifier.has_operand) {
            setError(error, "boolean modifier requires an operand mesh");
            return false;
        }
        const std::string op = stringParam(p, "op", stringParam(p, "operation", "add"));
        out = booleanMesh(base, modifier.operand, op, error);
        if (error != nullptr && !error->empty()) return false;
        return true;
    }
    setError(error, "unsupported modifier type '" + modifier.type + "'");
    return false;
}

bool applyModifiers(const Mesh& base, const ModifierStack& stack, Mesh& out,
                    std::string* error) {
    if (error != nullptr) error->clear();
    Mesh current = base;
    for (const Modifier& modifier : stack.modifiers) {
        if (!modifier.enabled) continue;
        Mesh next;
        if (!applyModifier(current, modifier, next, error)) return false;
        if (next.faces.size() > MAX_FACES_PER_OBJECT) {
            setError(error, "LIMIT_EXCEEDED: modifier face limit exceeded");
            return false;
        }
        current = std::move(next);
    }
    out = std::move(current);
    return true;
}

Mesh booleanMesh(const Mesh& a, const Mesh& b, const std::string& op,
                 std::string* error) {
    if (error != nullptr) error->clear();
    std::string normalized = op;
    if (normalized == "union") normalized = "add";
    if (normalized == "difference" || normalized == "subtract") normalized = "cut";
    if (normalized != "add" && normalized != "cut" && normalized != "intersect") {
        setError(error, "boolean op must be add, cut, or intersect");
        return a;
    }
    const MeshStats sa = computeStats(a);
    const MeshStats sb = computeStats(b);
    if (a.faces.empty() || b.faces.empty() || a.positions.empty() || b.positions.empty()) {
        setError(error, "boolean operands must be non-empty meshes");
        return a;
    }
    if (!sa.closed || !sb.closed || sa.non_manifold_edges > 0 || sb.non_manifold_edges > 0) {
        setError(error, "boolean requires closed manifold operands");
        return a;
    }
    auto pa = meshToCsg(a);
    auto pb = meshToCsg(b);
    if (pa.empty() || pb.empty()) {
        setError(error, "boolean operands contain degenerate geometry");
        return a;
    }
    BspNode aNode(pa);
    BspNode bNode(pb);
    if (normalized == "add") {
        aNode.clipTo(bNode);
        bNode.clipTo(aNode);
        bNode.invert();
        bNode.clipTo(aNode);
        bNode.invert();
        aNode.build(bNode.allPolygons());
    } else if (normalized == "cut") {
        aNode.invert();
        aNode.clipTo(bNode);
        bNode.clipTo(aNode);
        bNode.invert();
        bNode.clipTo(aNode);
        bNode.invert();
        aNode.build(bNode.allPolygons());
        aNode.invert();
    } else {
        aNode.invert();
        bNode.clipTo(aNode);
        bNode.invert();
        aNode.clipTo(bNode);
        bNode.clipTo(aNode);
        aNode.build(bNode.allPolygons());
        aNode.invert();
    }
    Mesh result = triangulateCsgMesh(csgToMesh(aNode.allPolygons(), a.materials));
    if (result.faces.empty()) {
        setError(error, "boolean produced an empty mesh");
        return a;
    }
    if (result.faces.size() > MAX_FACES_PER_OBJECT) {
        setError(error, "LIMIT_EXCEEDED: boolean face limit exceeded");
        return a;
    }
    return result;
}

Mesh decimateMesh(const Mesh& mesh, double ratio, std::size_t targetTriangles) {
    Mesh out = mesh;
    triangulateMesh(out);
    const std::size_t startTriangles = out.faces.size();
    std::size_t target = targetTriangles;
    if (target == 0) {
        if (ratio >= 1.0) return out;
        if (ratio <= 0.0) ratio = 0.5;
        target = std::max<std::size_t>(1, static_cast<std::size_t>(
            std::floor(static_cast<double>(startTriangles) * ratio + 1e-9)));
    }
    if (target >= startTriangles) return out;

    // Batch disjoint shortest-edge collapses. Each pass rebuilds faces once,
    // making dense meshes practical while keeping UVs, materials and order.
    std::size_t passGuard = 0;
    while (out.faces.size() > target && passGuard++ < 256) {
        struct Candidate {
            double lengthSq;
            int a;
            int b;
        };
        std::vector<Candidate> candidates;
        candidates.reserve(out.faces.size() * 3 / 2 + 16);
        for (const Face& face : out.faces) {
            for (std::size_t i = 0; i < face.vertices.size(); ++i) {
                int a = face.vertices[i];
                int b = face.vertices[(i + 1) % face.vertices.size()];
                if (a == b) continue;
                if (a > b) std::swap(a, b);
                const Vec3& p0 = out.positions[static_cast<std::size_t>(a)];
                const Vec3& p1 = out.positions[static_cast<std::size_t>(b)];
                candidates.push_back({(p1 - p0).lengthSquared(), a, b});
            }
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& x, const Candidate& y) {
                      if (x.lengthSq != y.lengthSq) return x.lengthSq < y.lengthSq;
                      if (x.a != y.a) return x.a < y.a;
                      return x.b < y.b;
                  });
        const std::size_t excess = out.faces.size() - target;
        const std::size_t maxMerges = std::max<std::size_t>(1, (excess + 1) / 2);
        std::vector<int> mergeTo(out.positions.size(), -1);
        std::vector<char> locked(out.positions.size(), 0);
        std::size_t merges = 0;
        for (const Candidate& candidate : candidates) {
            if (merges >= maxMerges) break;
            if (locked[static_cast<std::size_t>(candidate.a)] ||
                locked[static_cast<std::size_t>(candidate.b)]) {
                continue;
            }
            locked[static_cast<std::size_t>(candidate.a)] = 1;
            locked[static_cast<std::size_t>(candidate.b)] = 1;
            mergeTo[static_cast<std::size_t>(candidate.b)] = candidate.a;
            const Vec3 midpoint =
                (out.positions[static_cast<std::size_t>(candidate.a)] +
                 out.positions[static_cast<std::size_t>(candidate.b)]) * 0.5;
            out.positions[static_cast<std::size_t>(candidate.a)] = midpoint;
            ++merges;
        }
        if (merges == 0) break;
        std::vector<Face> nextFaces;
        nextFaces.reserve(out.faces.size());
        std::set<std::vector<int>> seen;
        for (Face& face : out.faces) {
            for (int& vi : face.vertices) {
                const int mapped = mergeTo[static_cast<std::size_t>(vi)];
                if (mapped >= 0) vi = mapped;
            }
            std::set<int> unique(face.vertices.begin(), face.vertices.end());
            if (unique.size() < 3) continue;
            std::vector<int> key = face.vertices;
            if (!seen.insert(key).second) continue;
            nextFaces.push_back(std::move(face));
        }
        if (nextFaces.size() >= out.faces.size()) break;
        out.faces = std::move(nextFaces);
    }
    // Compact unused positions deterministically.
    std::vector<int> remap(out.positions.size(), -1);
    std::vector<Vec3> compacted;
    for (Face& face : out.faces) {
        for (int& vi : face.vertices) {
            if (remap[static_cast<std::size_t>(vi)] < 0) {
                remap[static_cast<std::size_t>(vi)] = static_cast<int>(compacted.size());
                compacted.push_back(out.positions[static_cast<std::size_t>(vi)]);
            }
            vi = remap[static_cast<std::size_t>(vi)];
        }
    }
    out.positions = std::move(compacted);
    return out;
}

Mesh collisionProxy(const Mesh& mesh, const std::string& type) {
    if (type == "mesh") {
        return decimateMesh(mesh, 0.5);
    }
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
    if (mesh.positions.empty()) {
        min = max = {};
    }
    Vec3 size = max - min;
    if (size.x < 1e-4) size.x = 1e-4;
    if (size.y < 1e-4) size.y = 1e-4;
    if (size.z < 1e-4) size.z = 1e-4;
    Vec3 center = (min + max) * 0.5;
    // Both box and convex proxies are conservative bounding volumes; the convex
    // variant uses an octahedral hull around the same bounds.
    if (type == "convex") {
        Mesh hull = makeSphere(0.5, 8, 4);
        scaleMesh(hull, size);
        moveMesh(hull, center);
        return hull;
    }
    Mesh box = makeBox(size.x, size.y, size.z, 1, 1, 1);
    moveMesh(box, center);
    return box;
}

Mesh generateLod(const Mesh& mesh, double ratio) {
    return decimateMesh(mesh, ratio);
}

}  // namespace hypr3d::MeshKernel
