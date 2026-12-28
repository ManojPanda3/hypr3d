#pragma once

#include "hypr3d/json.hpp"
#include "hypr3d/math.hpp"

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace hypr3d::MeshKernel {

struct Material {
    std::string name = "default";
    Vec3 base_color{0.8, 0.8, 0.8};
    Vec3 emissive{0.0, 0.0, 0.0};
    double metallic = 0.0;
    double roughness = 0.5;
    double alpha = 1.0;
};

struct Face {
    std::vector<int> vertices;
    std::vector<Vec2> uvs;
    int material_slot = 0;
    bool smooth = false;
};

struct Mesh {
    std::vector<Vec3> positions;
    std::vector<Face> faces;
    std::vector<Material> materials;
    std::set<std::pair<int, int>> seams;

    std::size_t vertexCount() const { return positions.size(); }
    std::size_t faceCount() const { return faces.size(); }
};

using FaceSet = std::set<int>;
using VertexSet = std::set<int>;
using Edge = std::pair<int, int>;
using EdgeSet = std::set<Edge>;

struct MeshStats {
    std::size_t vertices = 0;
    std::size_t edges = 0;
    std::size_t faces = 0;
    std::size_t triangles = 0;
    std::size_t boundary_edges = 0;
    std::size_t non_manifold_edges = 0;
    bool closed = false;
};

struct UvMetrics {
    double average_texel_density = 0.0;
    double min_texel_density = 0.0;
    double max_texel_density = 0.0;
    double uv_coverage = 0.0;
    std::size_t out_of_range_faces = 0;
};

// --- Materials ---------------------------------------------------------------
Vec3 parseColorHex(const std::string& hex, bool* ok = nullptr);
std::string formatColorHex(const Vec3& color);
int addMaterial(Mesh& mesh, const Material& material);
int findMaterial(const Mesh& mesh, const std::string& name);
bool assignMaterial(Mesh& mesh, const std::vector<int>& faces, int slot);

// --- Primitives --------------------------------------------------------------
Mesh makeBox(double width, double depth, double height,
             int segmentsX = 1, int segmentsY = 1, int segmentsZ = 1);
Mesh makePlane(double width, double depth, int segmentsX = 1, int segmentsY = 1);
Mesh makePolygon(int sides, double radius, bool filled = true);
Mesh makeCylinder(double radius, double height, int sides = 16, bool caps = true);
Mesh makeCone(double radius, double height, int sides = 16, bool cap = true,
              double topRadius = 0.0);
Mesh makeLoft(const std::vector<std::vector<Vec3>>& rings, bool caps = true);
Mesh makeRevolve(const std::vector<Vec2>& profile, int segments = 24,
                 double angleDegrees = 360.0, bool caps = true, bool close = true);
Mesh makeSweep(const std::vector<Vec3>& path, double radius, int sides = 12,
               bool caps = true);
Mesh makeSphere(double radius, int segments = 16, int rings = 8);
Mesh makeIcosphere(double radius, int subdivisions = 1);
Mesh makeTorus(double majorRadius, double minorRadius,
               int majorSegments = 24, int minorSegments = 12);

// --- Geometry queries --------------------------------------------------------
Vec3 faceNormal(const Mesh& mesh, int faceIndex);
double faceArea(const Mesh& mesh, int faceIndex);
Vec3 faceCentroid(const Mesh& mesh, int faceIndex);
std::vector<std::vector<Vec3>> computeCornerNormals(const Mesh& mesh);
void setSmooth(Mesh& mesh, bool smooth, const FaceSet* faces = nullptr);
void autoSmooth(Mesh& mesh, double angleDegrees, const FaceSet* faces = nullptr);
MeshStats computeStats(const Mesh& mesh);

// --- Selection ---------------------------------------------------------------
FaceSet allFaces(const Mesh& mesh);
FaceSet selectFacesByNormal(const Mesh& mesh, char axis,
                            double minComponent = 0.0, double maxComponent = 1.0);
FaceSet selectFacesByMaterial(const Mesh& mesh, int slot);
FaceSet selectFacesByArea(const Mesh& mesh, double minArea, double maxArea);
FaceSet selectFacesByPosition(const Mesh& mesh, char axis,
                              double minValue, double maxValue);
FaceSet selectConnectedFaces(const Mesh& mesh, int seed);
EdgeSet allEdges(const Mesh& mesh);
EdgeSet boundaryEdges(const Mesh& mesh);
EdgeSet sharpEdges(const Mesh& mesh, double angleDegrees);
EdgeSet edgesOfFace(const Face& face);
EdgeSet edgesOfFaces(const Mesh& mesh, const FaceSet& faces);
FaceSet facesOfEdges(const Mesh& mesh, const EdgeSet& edges);
VertexSet verticesOfFaces(const Mesh& mesh, const FaceSet& faces);

template <typename Set>
Set setUnion(const Set& a, const Set& b) {
    Set result = a;
    result.insert(b.begin(), b.end());
    return result;
}

template <typename Set>
Set setIntersect(const Set& a, const Set& b) {
    Set result;
    for (const auto& item : a) {
        if (b.count(item) != 0) result.insert(item);
    }
    return result;
}

template <typename Set>
Set setDifference(const Set& a, const Set& b) {
    Set result;
    for (const auto& item : a) {
        if (b.count(item) == 0) result.insert(item);
    }
    return result;
}

// --- Transforms and placement ------------------------------------------------
void transformMesh(Mesh& mesh, const Mat4& matrix);
void moveMesh(Mesh& mesh, const Vec3& offset);
void rotateMesh(Mesh& mesh, const Vec3& degrees, const Vec3& pivot = {});
void scaleMesh(Mesh& mesh, const Vec3& factors, const Vec3& pivot = {});
void mirrorMesh(Mesh& mesh, char axis);
void alignMesh(Mesh& mesh, char axis, const std::string& mode, double target = 0.0);
void alignZ0(Mesh& mesh);
void snapMesh(Mesh& mesh, double step = 0.01);

// --- Direct edits ------------------------------------------------------------
bool extrudeFaces(Mesh& mesh, const FaceSet& faces, double distance,
                  std::string* error = nullptr);
bool insetFaces(Mesh& mesh, const FaceSet& faces, double amount,
                std::string* error = nullptr);
bool bevelEdges(Mesh& mesh, const EdgeSet& edges, double amount,
                int segments = 1, std::string* error = nullptr);
bool subdivideFaces(Mesh& mesh, const FaceSet& faces, int cuts = 1,
                    std::string* error = nullptr);
bool triangulateMesh(Mesh& mesh);
bool triangulateFaces(Mesh& mesh, const FaceSet& faces);
bool flipFaces(Mesh& mesh, const FaceSet* faces = nullptr);
bool recalcNormals(Mesh& mesh);
bool appendMesh(Mesh& destination, const Mesh& source);
Mesh joinMeshes(const std::vector<Mesh>& meshes);
std::vector<Mesh> separateByLooseParts(const Mesh& mesh);
std::vector<Mesh> separateByMaterial(const Mesh& mesh);

// --- UV operations -----------------------------------------------------------
void planarProjectUV(Mesh& mesh, char axis, double scale = 1.0,
                     const Vec2& offset = {});
void boxProjectUV(Mesh& mesh, double scale = 1.0, const Vec2& offset = {});
void scaleUVs(Mesh& mesh, const Vec2& scale);
void offsetUVs(Mesh& mesh, const Vec2& offset);
void markSeam(Mesh& mesh, int a, int b);
UvMetrics computeUvMetrics(const Mesh& mesh);

// --- Modifiers and game operations ------------------------------------------
struct Modifier {
    std::string name;
    std::string type;
    bool enabled = true;
    Json::Value params = Json::Value::object();
    Mesh operand;
    bool has_operand = false;
};

struct ModifierStack {
    std::vector<Modifier> modifiers;
};

bool addModifier(ModifierStack& stack, const std::string& type,
                 const Json::Value& params, const std::string& name,
                 std::string* error = nullptr, std::string* addedName = nullptr);
Modifier* findModifier(ModifierStack& stack, const std::string& name);
const Modifier* findModifier(const ModifierStack& stack, const std::string& name);
bool updateModifier(ModifierStack& stack, const std::string& name,
                    const Json::Value& params, std::string* error = nullptr);
bool removeModifier(ModifierStack& stack, const std::string& name,
                    std::string* error = nullptr);
bool reorderModifier(ModifierStack& stack, const std::string& name,
                     int newIndex, std::string* error = nullptr);
bool setModifierEnabled(ModifierStack& stack, const std::string& name,
                        bool enabled, std::string* error = nullptr);
bool applyModifier(const Mesh& base, const Modifier& modifier, Mesh& out,
                   std::string* error = nullptr);
bool applyModifiers(const Mesh& base, const ModifierStack& stack, Mesh& out,
                    std::string* error = nullptr);

Mesh booleanMesh(const Mesh& a, const Mesh& b, const std::string& op,
                 std::string* error = nullptr);
Mesh decimateMesh(const Mesh& mesh, double ratio,
                  std::size_t targetTriangles = 0);
Mesh collisionProxy(const Mesh& mesh, const std::string& type);
Mesh generateLod(const Mesh& mesh, double ratio);

}  // namespace hypr3d::MeshKernel
