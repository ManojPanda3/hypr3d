#include "hypr3d/io.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

#include "hypr3d/util.hpp"

namespace hypr3d::IO {
namespace {

void putU16(std::string& out, uint16_t v) {
    out.push_back(static_cast<char>(v & 0xff));
    out.push_back(static_cast<char>((v >> 8) & 0xff));
}
void putU32(std::string& out, uint32_t v) {
    out.push_back(static_cast<char>(v & 0xff));
    out.push_back(static_cast<char>((v >> 8) & 0xff));
    out.push_back(static_cast<char>((v >> 16) & 0xff));
    out.push_back(static_cast<char>((v >> 24) & 0xff));
}
void putF32(std::string& out, float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    putU32(out, bits);
}
uint32_t readU32(const std::string& s, std::size_t pos) {
    return static_cast<uint32_t>(static_cast<unsigned char>(s[pos])) |
           (static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 1])) << 8) |
           (static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 2])) << 16) |
           (static_cast<uint32_t>(static_cast<unsigned char>(s[pos + 3])) << 24);
}
float readF32(const std::string& s, std::size_t pos) {
    const uint32_t bits = readU32(s, pos);
    float v = 0.0f;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

struct ExportMesh {
    std::string object;
    MeshKernel::Mesh mesh;
};

std::vector<ExportMesh> gatherMeshes(const Document& doc, const Options& options,
                                     std::string& error) {
    std::vector<ExportMesh> result;
    if (!options.target.empty() && doc.objects.count(options.target) == 0) {
        error = "target object '" + options.target + "' does not exist";
        return result;
    }
    const double scale = options.units.empty() ? 1.0 : unitScaleFactor(options.units);
    for (const auto& [name, object] : doc.objects) {
        if (!options.target.empty() && name != options.target) continue;
        if (!object.visible) continue;
        std::string meshError;
        MeshKernel::Mesh mesh = evaluatedMesh(object, &meshError);
        if (!meshError.empty()) {
            error = "object '" + name + "': " + meshError;
            return result;
        }
        if (mesh.faces.empty()) continue;
        if (std::fabs(scale - 1.0) > 1e-12) {
            for (Vec3& p : mesh.positions) p *= scale;
        }
        if (options.triangulate) {
            std::string triError;
            if (!MeshKernel::triangulateMesh(mesh)) {
                error = "triangulation failed for '" + name + "'";
                return result;
            }
        }
        result.push_back({name, std::move(mesh)});
    }
    if (result.empty()) error = "no geometry to export";
    return result;
}

Json::Value vec3Array(const Vec3& v) {
    Json::Value arr = Json::Value::array();
    arr.push(Json::Value::number(v.x));
    arr.push(Json::Value::number(v.y));
    arr.push(Json::Value::number(v.z));
    return arr;
}

std::string toJsonString(const Json::Value& value) { return value.dump(false); }

std::string exportObj(const std::vector<ExportMesh>& meshes) {
    std::ostringstream out;
    out << "# hypr3d OBJ export\n";
    std::size_t vOffset = 0;
    std::size_t vtOffset = 0;
    std::size_t vnOffset = 0;
    for (const auto& em : meshes) {
        const auto& mesh = em.mesh;
        out << "o " << em.object << "\n";
        for (const Vec3& p : mesh.positions)
            out << "v " << formatFloat6(p.x) << " " << formatFloat6(p.y) << " " << formatFloat6(p.z) << "\n";
        std::vector<Vec2> uvs;
        std::vector<Vec3> normals;
        std::vector<std::vector<std::pair<std::size_t, std::size_t>>> cornerIndices;
        cornerIndices.reserve(mesh.faces.size());
        for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
            const auto& face = mesh.faces[fi];
            std::vector<std::pair<std::size_t, std::size_t>> faceCorners;
            const Vec3 n = MeshKernel::faceNormal(mesh, static_cast<int>(fi));
            for (std::size_t ci = 0; ci < face.vertices.size(); ++ci) {
                const Vec2 uv = ci < face.uvs.size() ? face.uvs[ci] : Vec2{};
                uvs.push_back(uv);
                normals.push_back(n);
                faceCorners.emplace_back(uvs.size(), normals.size());
            }
            cornerIndices.push_back(std::move(faceCorners));
        }
        for (const Vec2& uv : uvs)
            out << "vt " << formatFloat6(uv.x) << " " << formatFloat6(uv.y) << "\n";
        for (const Vec3& n : normals)
            out << "vn " << formatFloat6(n.x) << " " << formatFloat6(n.y) << " " << formatFloat6(n.z) << "\n";
        std::string currentMaterial;
        for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
            const auto& face = mesh.faces[fi];
            std::string material = "default";
            if (face.material_slot >= 0 &&
                static_cast<std::size_t>(face.material_slot) < mesh.materials.size() &&
                !mesh.materials[static_cast<std::size_t>(face.material_slot)].name.empty()) {
                material = mesh.materials[static_cast<std::size_t>(face.material_slot)].name;
            }
            if (material != currentMaterial) {
                out << "usemtl " << material << "\n";
                currentMaterial = material;
            }
            out << "f";
            for (std::size_t ci = 0; ci < face.vertices.size(); ++ci) {
                const int vi = face.vertices[ci];
                const auto& indices = cornerIndices[fi][ci];
                out << " " << (vOffset + static_cast<std::size_t>(vi) + 1)
                    << "/" << (vtOffset + indices.first)
                    << "/" << (vnOffset + indices.second);
            }
            out << "\n";
        }
        vOffset += mesh.positions.size();
        vtOffset += uvs.size();
        vnOffset += normals.size();
    }
    return out.str();
}

std::string exportStlBinary(const std::vector<ExportMesh>& meshes) {
    struct Tri { Vec3 a, b, c, n; };
    std::vector<Tri> tris;
    for (const auto& em : meshes) {
        const auto& mesh = em.mesh;
        for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
            const auto& face = mesh.faces[fi];
            if (face.vertices.size() < 3) continue;
            const Vec3 n = MeshKernel::faceNormal(mesh, static_cast<int>(fi));
            for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i) {
                const Vec3& a = mesh.positions[static_cast<std::size_t>(face.vertices[0])];
                const Vec3& b = mesh.positions[static_cast<std::size_t>(face.vertices[i])];
                const Vec3& c = mesh.positions[static_cast<std::size_t>(face.vertices[i + 1])];
                tris.push_back({a, b, c, n});
            }
        }
    }
    std::string out(80, '\0');
    const char header[] = "hypr3d binary STL";
    std::copy(header, header + sizeof(header) - 1, out.begin());
    putU32(out, static_cast<uint32_t>(tris.size()));
    for (const Tri& t : tris) {
        putF32(out, static_cast<float>(t.n.x)); putF32(out, static_cast<float>(t.n.y)); putF32(out, static_cast<float>(t.n.z));
        for (const Vec3* p : {&t.a, &t.b, &t.c}) {
            putF32(out, static_cast<float>(p->x)); putF32(out, static_cast<float>(p->y)); putF32(out, static_cast<float>(p->z));
        }
        putU16(out, 0);
    }
    return out;
}

std::string exportStlAscii(const std::vector<ExportMesh>& meshes) {
    std::ostringstream out;
    out << "solid hypr3d\n";
    for (const auto& em : meshes) {
        const auto& mesh = em.mesh;
        for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
            const auto& face = mesh.faces[fi];
            if (face.vertices.size() < 3) continue;
            const Vec3 n = MeshKernel::faceNormal(mesh, static_cast<int>(fi));
            for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i) {
                const Vec3& a = mesh.positions[static_cast<std::size_t>(face.vertices[0])];
                const Vec3& b = mesh.positions[static_cast<std::size_t>(face.vertices[i])];
                const Vec3& c = mesh.positions[static_cast<std::size_t>(face.vertices[i + 1])];
                out << "  facet normal " << formatFloat6(n.x) << " " << formatFloat6(n.y) << " " << formatFloat6(n.z) << "\n";
                out << "    outer loop\n";
                for (const Vec3* p : {&a, &b, &c})
                    out << "      vertex " << formatFloat6(p->x) << " " << formatFloat6(p->y) << " " << formatFloat6(p->z) << "\n";
                out << "    endloop\n  endfacet\n";
            }
        }
    }
    out << "endsolid hypr3d\n";
    return out.str();
}

struct GltfBuilder {
    std::string bin;
    Json::Value accessors = Json::Value::array();
    Json::Value bufferViews = Json::Value::array();
    Json::Value meshes = Json::Value::array();
    Json::Value nodes = Json::Value::array();
    Json::Value materials = Json::Value::array();
    std::map<std::string, int> materialIndex;

    std::size_t addAccessor(const std::string& data, const std::string& componentType, int count,
                            const std::string& type, bool hasMinMax = false, const Vec3* minP = nullptr,
                            const Vec3* maxP = nullptr) {
        while (bin.size() % 4 != 0) bin.push_back('\0');
        const std::size_t offset = bin.size();
        bin += data;
        Json::Value bv = Json::Value::object();
        bv.set("buffer", Json::Value::number(0));
        bv.set("byteOffset", Json::Value::number(static_cast<double>(offset)));
        bv.set("byteLength", Json::Value::number(static_cast<double>(data.size())));
        if (type == "VEC3") bv.set("target", Json::Value::number(34962));
        if (type == "SCALAR") bv.set("target", Json::Value::number(34963));
        bufferViews.push(bv);
        Json::Value acc = Json::Value::object();
        acc.set("bufferView", Json::Value::number(static_cast<double>(bufferViews.size() - 1)));
        uint32_t glComponent = 5126;
        if (componentType == "UNSIGNED_SHORT") glComponent = 5123;
        else if (componentType == "UNSIGNED_INT") glComponent = 5125;
        acc.set("componentType", Json::Value::number(glComponent));
        acc.set("count", Json::Value::number(count));
        acc.set("type", Json::Value::string(type));
        if (hasMinMax && minP && maxP) {
            acc.set("min", vec3Array(*minP));
            acc.set("max", vec3Array(*maxP));
        }
        accessors.push(acc);
        return accessors.size() - 1;
    }

    int materialFor(const MeshKernel::Material& mat) {
        auto it = materialIndex.find(mat.name);
        if (it != materialIndex.end()) return it->second;
        Json::Value m = Json::Value::object();
        m.set("name", Json::Value::string(mat.name));
        Json::Value pbr = Json::Value::object();
        Json::Value color = Json::Value::array();
        color.push(Json::Value::number(mat.base_color.x));
        color.push(Json::Value::number(mat.base_color.y));
        color.push(Json::Value::number(mat.base_color.z));
        color.push(Json::Value::number(mat.alpha));
        pbr.set("baseColorFactor", color);
        pbr.set("metallicFactor", Json::Value::number(mat.metallic));
        pbr.set("roughnessFactor", Json::Value::number(mat.roughness));
        m.set("pbrMetallicRoughness", pbr);
        if (mat.emissive.lengthSquared() > 0.0) m.set("emissiveFactor", vec3Array(mat.emissive));
        if (mat.alpha < 1.0) m.set("alphaMode", Json::Value::string("BLEND"));
        const int index = static_cast<int>(materials.size());
        materials.push(m);
        materialIndex[mat.name] = index;
        return index;
    }

    int addMesh(const std::string& name, const MeshKernel::Mesh& mesh, bool yUp) {
        const auto normals = MeshKernel::computeCornerNormals(mesh);
        Json::Value primitives = Json::Value::array();
        // Group faces by material slot
        std::map<int, std::vector<int>> bySlot;
        for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi)
            bySlot[mesh.faces[fi].material_slot].push_back(static_cast<int>(fi));
        for (const auto& [slot, faceIndices] : bySlot) {
            std::vector<Vec3> positions, norms;
            std::vector<Vec2> uvs;
            std::vector<uint32_t> indices;
            // Deduplicate corners that share an original vertex, normal, and UV.
            // Normals and positions are float in glTF, so key on their exact float
            // bit patterns to avoid merging visibly different corners.
            struct CornerKey {
                int vertex = 0;
                uint32_t bits[8] = {};
                bool operator==(const CornerKey& other) const {
                    return std::memcmp(this, &other, sizeof(CornerKey)) == 0;
                }
            };
            struct CornerHash {
                std::size_t operator()(const CornerKey& k) const {
                    std::size_t h = static_cast<std::size_t>(k.vertex);
                    for (uint32_t b : k.bits)
                        h ^= static_cast<std::size_t>(b) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
                    return h;
                }
            };
            auto floatBits = [](double v) {
                const float f = static_cast<float>(v);
                uint32_t bits = 0;
                std::memcpy(&bits, &f, sizeof(bits));
                return bits;
            };
            std::unordered_map<CornerKey, uint32_t, CornerHash> cornerMap;
            cornerMap.reserve(mesh.faces.size() * 3);
            for (int fi : faceIndices) {
                const auto& face = mesh.faces[static_cast<std::size_t>(fi)];
                if (face.vertices.size() < 3) continue;
                std::vector<uint32_t> faceCorners;
                faceCorners.reserve(face.vertices.size());
                for (std::size_t ci = 0; ci < face.vertices.size(); ++ci) {
                    const int vi = face.vertices[ci];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= mesh.positions.size()) continue;
                    const Vec3 rawP = mesh.positions[static_cast<std::size_t>(vi)];
                    const Vec3 p = yUp ? Vec3{rawP.x, rawP.z, -rawP.y} : rawP;
                    const Vec2 uv = ci < face.uvs.size() ? face.uvs[ci]
                                                         : (face.uvs.empty() ? Vec2{} : face.uvs[ci % face.uvs.size()]);
                    const Vec3 rawN = normals[static_cast<std::size_t>(fi)].empty()
                                          ? MeshKernel::faceNormal(mesh, fi)
                                          : normals[static_cast<std::size_t>(fi)][std::min(
                                                ci, normals[static_cast<std::size_t>(fi)].size() - 1)];
                    const Vec3 n = yUp ? Vec3{rawN.x, rawN.z, -rawN.y} : rawN;
                    CornerKey key;
                    key.vertex = vi;
                    key.bits[0] = floatBits(p.x); key.bits[1] = floatBits(p.y); key.bits[2] = floatBits(p.z);
                    key.bits[3] = floatBits(n.x); key.bits[4] = floatBits(n.y); key.bits[5] = floatBits(n.z);
                    key.bits[6] = floatBits(uv.x); key.bits[7] = floatBits(uv.y);
                    auto found = cornerMap.find(key);
                    uint32_t idx = 0;
                    if (found == cornerMap.end()) {
                        idx = static_cast<uint32_t>(positions.size());
                        positions.push_back(p);
                        norms.push_back(n);
                        uvs.push_back(uv);
                        cornerMap.emplace(key, idx);
                    } else {
                        idx = found->second;
                    }
                    faceCorners.push_back(idx);
                }
                for (std::size_t i = 1; i + 1 < faceCorners.size(); ++i) {
                    if (faceCorners[0] == faceCorners[i] || faceCorners[i] == faceCorners[i + 1] ||
                        faceCorners[0] == faceCorners[i + 1]) {
                        continue;
                    }
                    indices.push_back(faceCorners[0]);
                    indices.push_back(faceCorners[i]);
                    indices.push_back(faceCorners[i + 1]);
                }
            }
            if (indices.empty()) continue;
            Vec3 minP = positions[0], maxP = positions[0];
            for (const Vec3& p : positions) {
                minP.x = std::min(minP.x, p.x); minP.y = std::min(minP.y, p.y); minP.z = std::min(minP.z, p.z);
                maxP.x = std::max(maxP.x, p.x); maxP.y = std::max(maxP.y, p.y); maxP.z = std::max(maxP.z, p.z);
            }
            std::string posData, normData, uvData, idxData;
            for (const Vec3& p : positions) { putF32(posData, static_cast<float>(p.x)); putF32(posData, static_cast<float>(p.y)); putF32(posData, static_cast<float>(p.z)); }
            for (const Vec3& n : norms) { putF32(normData, static_cast<float>(n.x)); putF32(normData, static_cast<float>(n.y)); putF32(normData, static_cast<float>(n.z)); }
            for (const Vec2& uv : uvs) { putF32(uvData, static_cast<float>(uv.x)); putF32(uvData, static_cast<float>(uv.y)); }
            const bool useU16 = positions.size() <= 65535;
            if (useU16) {
                for (uint32_t idx : indices) putU16(idxData, static_cast<uint16_t>(idx));
            } else {
                for (uint32_t idx : indices) putU32(idxData, idx);
            }
            const std::size_t posAcc = addAccessor(posData, "FLOAT", static_cast<int>(positions.size()), "VEC3", true, &minP, &maxP);
            const std::size_t normAcc = addAccessor(normData, "FLOAT", static_cast<int>(norms.size()), "VEC3");
            const std::size_t uvAcc = addAccessor(uvData, "FLOAT", static_cast<int>(uvs.size()), "VEC2");
            const std::size_t idxAcc = addAccessor(idxData, useU16 ? "UNSIGNED_SHORT" : "UNSIGNED_INT",
                                                   static_cast<int>(indices.size()), "SCALAR");
            Json::Value prim = Json::Value::object();
            Json::Value attrs = Json::Value::object();
            attrs.set("POSITION", Json::Value::number(static_cast<double>(posAcc)));
            attrs.set("NORMAL", Json::Value::number(static_cast<double>(normAcc)));
            attrs.set("TEXCOORD_0", Json::Value::number(static_cast<double>(uvAcc)));
            prim.set("attributes", attrs);
            prim.set("indices", Json::Value::number(static_cast<double>(idxAcc)));
            int matIdx = 0;
            if (!mesh.materials.empty()) {
                const int slotIndex = std::clamp(slot, 0, static_cast<int>(mesh.materials.size()) - 1);
                matIdx = materialFor(mesh.materials[static_cast<std::size_t>(slotIndex)]);
            } else {
                MeshKernel::Material fallback;
                fallback.name = "default";
                matIdx = materialFor(fallback);
            }
            prim.set("material", Json::Value::number(matIdx));
            primitives.push(prim);
        }
        Json::Value m = Json::Value::object();
        m.set("name", Json::Value::string(name));
        m.set("primitives", primitives);
        meshes.push(m);
        return static_cast<int>(meshes.size() - 1);
    }

    static std::string meshSignature(const MeshKernel::Mesh& mesh) {
        std::ostringstream sig;
        sig.precision(17);
        const Vec3 origin = mesh.positions.empty() ? Vec3{} : mesh.positions[0];
        for (const Vec3& p : mesh.positions) {
            sig << (p.x - origin.x) << ',' << (p.y - origin.y) << ',' << (p.z - origin.z) << ';';
        }
        for (const auto& face : mesh.faces) {
            sig << "f:";
            for (int vi : face.vertices) sig << vi << ',';
            sig << "|uv:";
            for (const Vec2& uv : face.uvs) sig << uv.x << ',' << uv.y << ',';
            sig << "|m:" << face.material_slot << ':' << (face.smooth ? 1 : 0) << ';';
        }
        for (const auto& mat : mesh.materials) {
            sig << "mat:" << mat.name << ':' << mat.base_color.x << ',' << mat.base_color.y << ','
                << mat.base_color.z << ',' << mat.alpha << ',' << mat.metallic << ','
                << mat.roughness << ',' << mat.emissive.x << ',' << mat.emissive.y << ','
                << mat.emissive.z << ';';
        }
        return sig.str();
    }

    Json::Value build(const std::vector<ExportMesh>& exportMeshes, const Document& doc,
                      bool yUp = true, bool instance = true) {
        struct MeshCacheEntry {
            int meshIndex = -1;
            Vec3 origin{};
        };
        std::map<std::string, int> nodeIndex;
        std::map<std::string, MeshCacheEntry> meshIndexCache;
        for (const auto& em : exportMeshes) {
            int meshIndex = -1;
            Vec3 instanceTranslation{};
            if (instance) {
                const std::string key = meshSignature(em.mesh);
                const auto cached = meshIndexCache.find(key);
                if (cached != meshIndexCache.end()) {
                    meshIndex = cached->second.meshIndex;
                    if (!em.mesh.positions.empty()) {
                        instanceTranslation = em.mesh.positions[0] - cached->second.origin;
                    }
                } else {
                    meshIndex = addMesh(em.object, em.mesh, yUp);
                    meshIndexCache[key] = MeshCacheEntry{
                        meshIndex, em.mesh.positions.empty() ? Vec3{} : em.mesh.positions[0]};
                }
            } else {
                meshIndex = addMesh(em.object, em.mesh, yUp);
            }
            Json::Value node = Json::Value::object();
            node.set("name", Json::Value::string(em.object));
            node.set("mesh", Json::Value::number(meshIndex));
            if (instanceTranslation.lengthSquared() > 1e-24) {
                const Vec3 t = yUp
                                   ? Vec3{instanceTranslation.x, instanceTranslation.z,
                                          -instanceTranslation.y}
                                   : instanceTranslation;
                node.set("translation", vec3Array(t));
            }
            // sockets as empty child nodes
            Json::Value children = Json::Value::array();
            const auto it = doc.objects.find(em.object);
            if (it != doc.objects.end()) {
                const auto& object = it->second;
                for (const auto& [childName, child] : doc.objects) {
                    if (child.parent == em.object && doc.objects.count(childName) != 0) {
                        // added as child names below after indices are known
                    }
                }
                for (const auto& [socketName, position] : object.sockets) {
                    Json::Value sn = Json::Value::object();
                    sn.set("name", Json::Value::string(em.object + "_" + socketName));
                    Json::Value tr = Json::Value::array();
                    const Vec3 sp = yUp ? Vec3{position.x, position.z, -position.y} : position;
                    tr.push(Json::Value::number(sp.x)); tr.push(Json::Value::number(sp.y)); tr.push(Json::Value::number(sp.z));
                    sn.set("translation", tr);
                    const int si = static_cast<int>(nodes.size());
                    nodes.push(sn);
                    children.push(Json::Value::number(si));
                }
            }
            if (children.size() > 0) node.set("children", children);
            const int ni = static_cast<int>(nodes.size());
            nodes.push(node);
            nodeIndex[em.object] = ni;
        }
        // Add hierarchy parent/child relationships among exported nodes
        for (const auto& [name, idx] : nodeIndex) {
            const auto it = doc.objects.find(name);
            if (it == doc.objects.end() || it->second.parent.empty()) continue;
            auto pIdx = nodeIndex.find(it->second.parent);
            if (pIdx == nodeIndex.end()) continue;
            Json::Value& parentNode = nodes[static_cast<std::size_t>(pIdx->second)];
            Json::Value children = Json::Value::array();
            if (const Json::Value* existing = parentNode.find("children")) {
                if (existing->isArray()) children = *existing;
            }
            bool exists = false;
            for (const auto& c : children.asArray()) if (c.isNumber() && static_cast<int>(c.asNumber()) == idx) exists = true;
            if (!exists) {
                children.push(Json::Value::number(idx));
                parentNode.set("children", children);
            }
        }
        Json::Value root = Json::Value::object();
        Json::Value asset = Json::Value::object();
        asset.set("version", Json::Value::string("2.0"));
        asset.set("generator", Json::Value::string("hypr3d 0.1"));
        root.set("asset", asset);
        root.set("scene", Json::Value::number(0));
        Json::Value scenes = Json::Value::array();
        Json::Value scene = Json::Value::object();
        Json::Value sceneNodes = Json::Value::array();
        for (const auto& [name, idx] : nodeIndex) {
            const auto it = doc.objects.find(name);
            if (it != doc.objects.end() && nodeIndex.count(it->second.parent) != 0 && !it->second.parent.empty()) continue;
            sceneNodes.push(Json::Value::number(idx));
        }
        scene.set("nodes", sceneNodes);
        scenes.push(scene);
        root.set("scenes", scenes);
        root.set("nodes", nodes);
        root.set("meshes", meshes);
        root.set("materials", materials);
        root.set("accessors", accessors);
        root.set("bufferViews", bufferViews);
        if (!bin.empty()) {
            root.set("buffers", Json::Value::array());
            Json::Value buf = Json::Value::object();
            while (bin.size() % 4 != 0) bin.push_back('\0');
            buf.set("byteLength", Json::Value::number(static_cast<double>(bin.size())));
            root["buffers"].push(buf);
        }
        return root;
    }
};

std::string exportGltf(const std::vector<ExportMesh>& meshes, const Document& doc, bool binary,
                       bool yUp, bool instance) {
    GltfBuilder builder;
    Json::Value root = builder.build(meshes, doc, yUp, instance);
    if (binary) {
        while (builder.bin.size() % 4 != 0) builder.bin.push_back('\0');
        std::string json = toJsonString(root);
        while (json.size() % 4 != 0) json.push_back(' ');
        std::string out;
        out += "glTF";
        putU32(out, 2);
        const uint32_t total = static_cast<uint32_t>(12 + 8 + json.size() + (builder.bin.empty() ? 0 : 8 + builder.bin.size()));
        putU32(out, total);
        putU32(out, static_cast<uint32_t>(json.size()));
        out += "JSON";
        out += json;
        if (!builder.bin.empty()) {
            putU32(out, static_cast<uint32_t>(builder.bin.size()));
            out.append("BIN\0", 4);
            out += builder.bin;
        }
        return out;
    }
    if (!builder.bin.empty()) {
        Json::Value& buf = root["buffers"];
        if (buf.isArray() && buf.size() > 0) {
            Json::Value& b = buf[0];
            b.set("uri", Json::Value::string("data:application/octet-stream;base64," + base64Encode(builder.bin)));
        }
    }
    return toJsonString(root);
}

bool parseObj(const std::string& text, Document& doc, std::string& error) {
    std::vector<Vec3> positions;
    std::vector<Vec2> uvs;
    std::istringstream in(text);
    std::string line;
    std::map<std::string, SceneObject> objects;
    std::string current = "obj";
    std::map<std::string, int> materialSlots;
    MeshKernel::Material defaultMat;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ls(line);
        std::string tag;
        if (!(ls >> tag) || tag.empty() || tag[0] == '#') continue;
        if (tag == "o" || tag == "g") {
            std::string name;
            ls >> name;
            if (!name.empty()) current = name;
            continue;
        }
        if (tag == "v") {
            Vec3 p;
            if (!(ls >> p.x >> p.y >> p.z)) { error = "invalid OBJ vertex"; return false; }
            positions.push_back(p);
            continue;
        }
        if (tag == "vt") {
            Vec2 uv;
            if (!(ls >> uv.x)) { error = "invalid OBJ uv"; return false; }
            if (!(ls >> uv.y)) uv.y = 0.0;
            uvs.push_back(uv);
            continue;
        }
        if (tag == "vn" || tag == "usemtl" || tag == "mtllib" || tag == "s") {
            if (tag == "usemtl") {
                std::string matName;
                ls >> matName;
                if (!matName.empty() && materialSlots.count(matName) == 0) {
                    auto& obj = objects[current];
                    int slot = MeshKernel::findMaterial(obj.mesh, matName);
                    if (slot < 0) {
                        MeshKernel::Material mat;
                        mat.name = matName;
                        slot = MeshKernel::addMaterial(obj.mesh, mat);
                    }
                    materialSlots[matName] = slot;
                }
            }
            continue;
        }
        if (tag == "f") {
            auto& obj = objects[current];
            if (obj.name.empty()) obj.name = current;
            if (obj.mesh.materials.empty()) {
                MeshKernel::Material mat = defaultMat;
                mat.name = "default";
                MeshKernel::addMaterial(obj.mesh, mat);
            }
            MeshKernel::Face face;
            bool hasValidUvs = true;
            std::string token;
            while (ls >> token) {
                const auto slash = token.find('/');
                const std::string vpart = slash == std::string::npos ? token : token.substr(0, slash);
                std::size_t p1 = token.find('/', slash == std::string::npos ? token.size() : slash + 1);
                const std::string tpart = (slash != std::string::npos && p1 != slash + 1)
                                              ? token.substr(slash + 1, p1 == std::string::npos ? std::string::npos : p1 - slash - 1)
                                              : "";
                auto parseInt = [](const std::string& s) -> int {
                    return s.empty() ? 0 : std::stoi(s);
                };
                int vi = 0, ti = 0;
                try { vi = parseInt(vpart); ti = parseInt(tpart); } catch (...) { error = "invalid OBJ face index"; return false; }
                const int count = static_cast<int>(positions.size());
                if (vi < 0) vi = count + vi + 1;
                if (vi <= 0 || vi > count) { error = "OBJ face vertex index out of range"; return false; }
                face.vertices.push_back(vi - 1);
                if (ti != 0) {
                    int tcount = static_cast<int>(uvs.size());
                    if (ti < 0) ti = tcount + ti + 1;
                    if (hasValidUvs && ti >= 1 && ti <= tcount) {
                        face.uvs.push_back(uvs[static_cast<std::size_t>(ti - 1)]);
                    } else {
                        // Missing/invalid texture index: face has no valid UVs.
                        hasValidUvs = false;
                        face.uvs.clear();
                    }
                }
            }
            if (face.vertices.size() < 3) { error = "OBJ face has fewer than 3 vertices"; return false; }
            obj.mesh.faces.push_back(std::move(face));
            continue;
        }
    }
    if (objects.empty()) { error = "OBJ contains no geometry"; return false; }
    Document parsed;
    for (auto& [name, obj] : objects) {
        obj.name = name;
        obj.mesh.positions = positions;
        // Compact remap positions used by this object
        std::map<int, int> remap;
        MeshKernel::Mesh compact;
        compact.materials = obj.mesh.materials;
        for (auto& face : obj.mesh.faces) {
            for (int& vi : face.vertices) {
                auto it = remap.find(vi);
                if (it == remap.end()) {
                    const int ni = static_cast<int>(compact.positions.size());
                    remap[vi] = ni;
                    compact.positions.push_back(positions[static_cast<std::size_t>(vi)]);
                    vi = ni;
                } else {
                    vi = it->second;
                }
            }
            compact.faces.push_back(face);
        }
        obj.mesh = std::move(compact);
        parsed.objects[name] = std::move(obj);
    }
    doc = std::move(parsed);
    return true;
}

bool parseStl(const std::string& data, Document& doc, std::string& error) {
    MeshKernel::Mesh mesh;
    auto addTri = [&](const Vec3& a, const Vec3& b, const Vec3& c) {
        const int base = static_cast<int>(mesh.positions.size());
        mesh.positions.push_back(a); mesh.positions.push_back(b); mesh.positions.push_back(c);
        MeshKernel::Face face;
        face.vertices = {base, base + 1, base + 2};
        face.uvs = {{0, 0}, {1, 0}, {0, 1}};
        mesh.faces.push_back(face);
    };
    bool parsedBinary = false;
    if (data.size() >= 84) {
        const uint32_t count = readU32(data, 80);
        if (data.size() == 84 + static_cast<std::size_t>(count) * 50) {
            std::size_t pos = 84;
            for (uint32_t i = 0; i < count; ++i) {
                pos += 12; // normal
                Vec3 a{readF32(data, pos), readF32(data, pos + 4), readF32(data, pos + 8)}; pos += 12;
                Vec3 b{readF32(data, pos), readF32(data, pos + 4), readF32(data, pos + 8)}; pos += 12;
                Vec3 c{readF32(data, pos), readF32(data, pos + 4), readF32(data, pos + 8)}; pos += 12;
                addTri(a, b, c);
                pos += 2;
            }
            parsedBinary = true;
        }
    }
    if (!parsedBinary) {
        std::istringstream in(data);
        std::string line;
        std::vector<Vec3> verts;
        while (std::getline(in, line)) {
            std::istringstream ls(line);
            std::string tag;
            if (!(ls >> tag)) continue;
            if (tag == "vertex") {
                Vec3 p;
                if (!(ls >> p.x >> p.y >> p.z)) { error = "invalid ASCII STL vertex"; return false; }
                verts.push_back(p);
                if (verts.size() == 3) { addTri(verts[0], verts[1], verts[2]); verts.clear(); }
            }
        }
        if (verts.size() != 0) { error = "incomplete ASCII STL facet"; return false; }
    }
    if (mesh.faces.empty()) { error = "STL contains no geometry"; return false; }
    MeshKernel::Material mat;
    mat.name = "default";
    MeshKernel::addMaterial(mesh, mat);
    Document parsed;
    SceneObject obj;
    obj.name = "stl";
    obj.mesh = std::move(mesh);
    parsed.objects[obj.name] = std::move(obj);
    doc = std::move(parsed);
    return true;
}

}  // namespace

std::string formatFromPath(const std::string& path) {
    const auto dot = path.rfind('.');
    if (dot == std::string::npos) return "native";
    std::string ext = path.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == "glb") return "glb";
    if (ext == "gltf") return "gltf";
    if (ext == "obj") return "obj";
    if (ext == "stl") return "stl";
    if (ext == "hypr3d" || ext == "json") return "native";
    return ext;
}

std::string extensionForFormat(const std::string& format) {
    if (format == "glb") return ".glb";
    if (format == "gltf") return ".gltf";
    if (format == "obj") return ".obj";
    if (format == "stl" || format == "stl_ascii") return ".stl";
    return ".hypr3d";
}

std::string serialize(const Document& doc, const std::string& formatIn, const Options& options,
                      std::string& error) {
    std::string format = formatIn;
    if (format.empty()) format = "native";
    if (format == "native") {
        return doc.canonicalString();
    }
    std::vector<ExportMesh> meshes = gatherMeshes(doc, options, error);
    if (!error.empty()) return {};
    if (format == "obj") return exportObj(meshes);
    if (format == "stl") return exportStlBinary(meshes);
    if (format == "stl_ascii") return exportStlAscii(meshes);
    if (format == "gltf") return exportGltf(meshes, doc, false, options.yUp, options.instance);
    if (format == "glb") return exportGltf(meshes, doc, true, options.yUp, options.instance);
    error = "unsupported export format '" + format + "'";
    return {};
}

bool save(const Document& doc, const std::string& path, const std::string& formatIn,
          const Options& options, Result& out) {
    out = {};
    out.path = path;
    out.format = formatIn.empty() ? formatFromPath(path) : formatIn;
    if (!options.target.empty() && doc.objects.count(options.target) == 0) {
        out.error = "target object '" + options.target + "' does not exist";
        return false;
    }
    if (!options.units.empty()) {
        const bool valid = options.units == "mm" || options.units == "cm" || options.units == "m" ||
                           options.units == "in" || options.units == "ft";
        if (!valid) {
            out.error = "invalid units '" + options.units + "'";
            return false;
        }
    }
    std::string error;
    std::string data = serialize(doc, out.format, options, error);
    if (!error.empty()) { out.error = error; return false; }
    if (!atomicWriteFile(path, data, error)) { out.error = error; return false; }
    out.ok = true;
    out.bytes = data.size();
    return true;
}

bool load(const std::string& path, Document& out, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { error = "cannot open file '" + path + "'"; return false; }
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string format = formatFromPath(path);
    if (format == "native") {
        Json::Value value;
        if (!Json::tryParse(data, value, error)) return false;
        return Document::fromJson(value, out, error);
    }
    if (format == "obj") return parseObj(data, out, error);
    if (format == "stl") return parseStl(data, out, error);
    error = "unsupported import format '" + format + "'";
    return false;
}

}  // namespace hypr3d::IO
