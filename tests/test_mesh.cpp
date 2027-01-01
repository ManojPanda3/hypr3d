#include "hypr3d/mesh.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

using namespace hypr3d;
using namespace hypr3d::MeshKernel;

namespace {

bool near(double a, double b, double epsilon = 1e-6) {
    return std::fabs(a - b) <= epsilon;
}

void testPrimitives() {
    const Mesh box = makeBox(2.0, 4.0, 6.0);
    MeshStats stats = computeStats(box);
    assert(stats.vertices == 8);
    assert(stats.faces == 6);
    assert(stats.edges == 12);
    assert(stats.triangles == 12);
    assert(stats.closed);
    for (int fi = 0; fi < 6; ++fi) {
        const Vec3 n = faceNormal(box, fi);
        assert(n.dot(faceCentroid(box, fi)) > 0.0);
    }

    assert(computeStats(makePlane(2.0, 2.0, 2, 2)).faces == 4);
    assert(computeStats(makePlane(2.0, 2.0, 2, 2)).boundary_edges == 8);
    assert(computeStats(makePolygon(6, 1.0)).faces == 1);
    assert(computeStats(makeCylinder(1.0, 2.0, 12)).closed);
    assert(computeStats(makeCone(1.0, 2.0, 12)).closed);
    assert(computeStats(makeSphere(1.0, 12, 6)).closed);
    assert(computeStats(makeIcosphere(1.0, 1)).closed);
    assert(computeStats(makeIcosphere(1.0, 2)).faces == 320);
    assert(computeStats(makeTorus(2.0, 0.5, 12, 6)).closed);
    const Mesh frustum = makeCone(2.0, 4.0, 24, true, 1.0);
    assert(computeStats(frustum).closed);
    assert(frustum.faces.size() == 26);
    const Mesh loft = makeLoft(
        {{{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}},
         {{2, 0, 2}, {0, 2, 2}, {-2, 0, 2}, {0, -2, 2}},
         {{0.5, 0, 4}, {0, 0.5, 4}, {-0.5, 0, 4}, {0, -0.5, 4}}},
        true);
    assert(computeStats(loft).closed);
    assert(loft.faces.size() == 10);
    const Mesh lathe = makeRevolve({{0.5, 0}, {1, 0}, {1, 1}, {0.5, 1}}, 12, 360.0);
    assert(lathe.faces.size() == 48);
    assert(computeStats(lathe).closed);
    assert(computeStats(lathe).faces == 48);
    const Mesh axisLathe = makeRevolve({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, 12, 360.0);
    assert(axisLathe.faces.size() == 36);
    assert(computeStats(axisLathe).closed);
    assert(computeStats(axisLathe).faces == 36);
    const Mesh partialLathe =
        makeRevolve({{0, 0}, {1, 0}, {1, 2}, {0, 1.5}}, 12, 180.0, true, true);
    assert(partialLathe.faces.size() == 38);
    assert(computeStats(partialLathe).closed);
    assert(computeStats(partialLathe).faces == 38);
    const Mesh sweep = makeSweep({{0, 0, 0}, {0, 0, 2}, {1, 0, 4}}, 0.25, 8, true);
    assert(computeStats(sweep).closed);
    assert(sweep.faces.size() == 18);
}

void testTransformsAndSelection() {
    Mesh mesh = makeBox(2.0, 2.0, 2.0);
    alignZ0(mesh);
    double minZ = mesh.positions[0].z;
    double maxZ = mesh.positions[0].z;
    for (const Vec3& p : mesh.positions) {
        minZ = std::min(minZ, p.z);
        maxZ = std::max(maxZ, p.z);
    }
    assert(near(minZ, 0.0));
    assert(near(maxZ, 2.0));

    moveMesh(mesh, {1.0, 0.0, 0.0});
    alignMesh(mesh, 'x', "center", 0.0);
    double minX = mesh.positions[0].x;
    double maxX = mesh.positions[0].x;
    for (const Vec3& p : mesh.positions) {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
    }
    assert(near(minX + maxX, 0.0));

    rotateMesh(mesh, {0.0, 0.0, 90.0});
    mirrorMesh(mesh, 'x');
    const MeshStats stats = computeStats(mesh);
    assert(stats.closed);
    double volume = 0.0;
    for (int fi = 0; fi < static_cast<int>(mesh.faces.size()); ++fi) {
        const Face& face = mesh.faces[static_cast<std::size_t>(fi)];
        const Vec3& p0 = mesh.positions[static_cast<std::size_t>(face.vertices[0])];
        const Vec3& p1 = mesh.positions[static_cast<std::size_t>(face.vertices[1])];
        const Vec3& p2 = mesh.positions[static_cast<std::size_t>(face.vertices[2])];
        volume += p0.dot(p1.cross(p2)) / 6.0;
    }
    assert(volume > 0.0);

    Mesh cube = makeBox(2.0, 2.0, 2.0);
    const Vec3 topCenter = faceCentroid(cube, 1);
    assert(faceNormal(cube, 1).dot(topCenter) > 0.0);
    const FaceSet top = selectFacesByNormal(cube, 'z', 0.99, 1.0);
    assert(top.size() == 1);
    assert(top.count(1) == 1);
    assert(selectFacesByArea(cube, 3.9, 4.1).size() == 6);
    assert(selectFacesByPosition(cube, 'z', 0.9, 1.1).size() == 1);
    assert(selectConnectedFaces(cube, 0).size() == 6);
    assert(boundaryEdges(cube).empty());
    assert(sharpEdges(cube, 45.0).size() == 12);

    Material paint;
    paint.name = "paint";
    bool colorOk = false;
    paint.base_color = parseColorHex("#ff8000", &colorOk);
    assert(colorOk);
    assert(formatColorHex(paint.base_color) == "#ff8000");
    const int slot = addMaterial(cube, paint);
    assert(slot == 1);
    assert(findMaterial(cube, "paint") == 1);
    assert(assignMaterial(cube, {1}, slot));
    assert(selectFacesByMaterial(cube, 1).size() == 1);
}

void testEdits() {
    Mesh box = makeBox(2.0, 2.0, 2.0);
    FaceSet top = selectFacesByNormal(box, 'z', 0.99, 1.0);
    std::string error;
    assert(extrudeFaces(box, top, 1.0, &error));
    assert(computeStats(box).closed);
    double maxZ = 0.0;
    for (const Vec3& p : box.positions) maxZ = std::max(maxZ, p.z);
    assert(near(maxZ, 2.0));

    Mesh inset = makeBox(2.0, 2.0, 2.0);
    FaceSet insetTop = selectFacesByNormal(inset, 'z', 0.99, 1.0);
    assert(insetFaces(inset, insetTop, 0.25, &error));
    assert(computeStats(inset).closed);
    assert(inset.faces.size() == 6 + 4);

    Mesh sub = makeBox(2.0, 2.0, 2.0);
    assert(subdivideFaces(sub, allFaces(sub), 1, &error));
    assert(sub.faces.size() == 24);
    assert(computeStats(sub).closed);
    assert(computeStats(sub).triangles == 48);

    Mesh tri = makeBox(2.0, 2.0, 2.0);
    assert(triangulateMesh(tri));
    assert(tri.faces.size() == 12);
    assert(computeStats(tri).triangles == 12);

    Mesh flipped = makeBox(2.0, 2.0, 2.0);
    flipFaces(flipped);
    double invertedVolume = 0.0;
    for (int fi = 0; fi < 6; ++fi) {
        const Face& face = flipped.faces[static_cast<std::size_t>(fi)];
        const Vec3& p0 = flipped.positions[static_cast<std::size_t>(face.vertices[0])];
        const Vec3& p1 = flipped.positions[static_cast<std::size_t>(face.vertices[1])];
        const Vec3& p2 = flipped.positions[static_cast<std::size_t>(face.vertices[2])];
        invertedVolume += p0.dot(p1.cross(p2)) / 6.0;
    }
    assert(invertedVolume < 0.0);
    assert(recalcNormals(flipped));
    double fixedVolume = 0.0;
    for (int fi = 0; fi < 6; ++fi) {
        const Face& face = flipped.faces[static_cast<std::size_t>(fi)];
        const Vec3& p0 = flipped.positions[static_cast<std::size_t>(face.vertices[0])];
        const Vec3& p1 = flipped.positions[static_cast<std::size_t>(face.vertices[1])];
        const Vec3& p2 = flipped.positions[static_cast<std::size_t>(face.vertices[2])];
        fixedVolume += p0.dot(p1.cross(p2)) / 6.0;
    }
    assert(fixedVolume > 0.0);

    Mesh joined = joinMeshes({makeBox(1, 1, 1), makeBox(1, 1, 1)});
    assert(joined.faces.size() == 12);
    const auto parts = separateByLooseParts(joined);
    assert(parts.size() == 2);
    assert(parts[0].faces.size() == 6);

    Mesh materialBox = makeBox(2, 2, 2);
    Material red;
    red.name = "red";
    red.base_color = parseColorHex("#ff0000");
    const int redSlot = addMaterial(materialBox, red);
    assignMaterial(materialBox, {0, 1}, redSlot);
    const auto byMaterial = separateByMaterial(materialBox);
    assert(byMaterial.size() == 2);
    assert(byMaterial[0].materials[0].name == "default");
    assert(byMaterial[1].materials[0].name == "red");

    Mesh uvBox = makeBox(2.0, 2.0, 2.0);
    planarProjectUV(uvBox, 'z', 0.25, {0.5, 0.5});
    scaleUVs(uvBox, {2.0, 2.0});
    offsetUVs(uvBox, {0.0, 0.0});
    const UvMetrics metrics = computeUvMetrics(uvBox);
    assert(metrics.out_of_range_faces > 0);
    assert(metrics.uv_coverage > 0.0);

    Mesh beveled = makeBox(2.0, 2.0, 2.0);
    const EdgeSet edges = allEdges(beveled);
    Edge first = *edges.begin();
    assert(bevelEdges(beveled, {first}, 0.1, 1, &error));
    assert(beveled.faces.size() > 6);

    assert(!extrudeFaces(beveled, {}, 1.0, &error));
    assert(!extrudeFaces(beveled, {999}, 1.0, &error));
}

void testNormals() {
    Mesh box = makeBox(2.0, 2.0, 2.0);
    for (Face& face : box.faces) face.smooth = true;
    const auto normals = computeCornerNormals(box);
    assert(normals.size() == 6);
    for (const auto& faceNormals : normals) {
        for (const Vec3& n : faceNormals) {
            assert(near(n.length(), 1.0, 1e-5));
        }
    }
    Mesh sharpBox = makeBox(2, 2, 2);
    autoSmooth(sharpBox, 45.0);
    for (const Face& face : sharpBox.faces) assert(!face.smooth);
    Mesh round = makeCylinder(1, 2, 12);
    autoSmooth(round, 45.0);
    int smoothCount = 0;
    for (const Face& face : round.faces) smoothCount += face.smooth ? 1 : 0;
    assert(smoothCount == 12);
    setSmooth(sharpBox, true);
    for (const Face& face : sharpBox.faces) assert(face.smooth);
}

void testClosedManifoldBevelAndBooleans() {
    std::string error;
    Mesh box = makeBox(2.0, 2.0, 2.0);
    assert(bevelEdges(box, allEdges(box), 0.05, 1, &error));
    MeshStats bevelStats = computeStats(box);
    assert(bevelStats.closed);
    assert(bevelStats.boundary_edges == 0);
    assert(bevelStats.non_manifold_edges == 0);
    assert(bevelStats.faces == 26);

    Mesh cut = booleanMesh(box, makeCylinder(0.4, 4.0, 16), "cut", &error);
    assert(error.empty());
    MeshStats cutStats = computeStats(cut);
    assert(cutStats.closed);
    assert(cutStats.boundary_edges == 0);
    assert(cutStats.non_manifold_edges == 0);

    Mesh chained = booleanMesh(cut, makeCylinder(0.3, 4.0, 12), "cut", &error);
    assert(error.empty());
    MeshStats chainedStats = computeStats(chained);
    assert(chainedStats.closed);
    assert(chainedStats.boundary_edges == 0);
    assert(chainedStats.non_manifold_edges == 0);
}

void testLoftBooleanRegressions() {
    // Regression: cutting a lofted hull with cylinders used to explode the
    // triangle count (~24k tris from ~600) and leave degenerate faces.
    std::string error;
    const std::vector<std::vector<Vec3>> rings = {
        {{-0.9, -2.2, 0.2}, {0.9, -2.2, 0.2}, {0.9, -2.2, 0.6}, {-0.9, -2.2, 0.6}},
        {{-1.0, -1.1, 0.15}, {1.0, -1.1, 0.15}, {1.0, -1.1, 0.85}, {-1.0, -1.1, 0.85}},
        {{-1.0, 0.0, 0.12}, {1.0, 0.0, 0.12}, {1.0, 0.0, 0.8}, {-1.0, 0.0, 0.8}},
        {{-0.95, 1.1, 0.14}, {0.95, 1.1, 0.14}, {0.95, 1.1, 0.85}, {-0.95, 1.1, 0.85}},
        {{-0.85, 2.2, 0.25}, {0.85, 2.2, 0.25}, {0.85, 2.2, 0.7}, {-0.85, 2.2, 0.7}},
    };
    Mesh hull = makeLoft(rings, true);
    const MeshStats hullStats = computeStats(hull);
    assert(hullStats.closed);
    assert(hullStats.faces < 200);

    Mesh frontCut;
    rotateMesh(frontCut = makeCylinder(0.4, 2.0, 24), {0, 90, 0});
    moveMesh(frontCut, {-0.9, -1.1, 0.45});
    Mesh once = booleanMesh(hull, frontCut, "cut", &error);
    assert(error.empty());
    const MeshStats onceStats = computeStats(once);
    assert(onceStats.closed);
    assert(onceStats.boundary_edges == 0);
    assert(onceStats.non_manifold_edges == 0);
    assert(onceStats.triangles < 1500);

    Mesh rearCut = makeCylinder(0.4, 2.0, 24);
    rotateMesh(rearCut, {0, 90, 0});
    moveMesh(rearCut, {0.9, 0.6, 0.45});
    Mesh twice = booleanMesh(once, rearCut, "cut", &error);
    assert(error.empty());
    const MeshStats twiceStats = computeStats(twice);
    assert(twiceStats.closed);
    assert(twiceStats.boundary_edges == 0);
    assert(twiceStats.non_manifold_edges == 0);
    assert(twiceStats.triangles < 2000);
    for (std::size_t fi = 0; fi < twice.faces.size(); ++fi) {
        assert(faceArea(twice, static_cast<int>(fi)) > 1e-10);
    }
}

}  // namespace

int main() {
    testPrimitives();
    testTransformsAndSelection();
    testEdits();
    testNormals();
    testClosedManifoldBevelAndBooleans();
    testLoftBooleanRegressions();
    std::cout << "Mesh tests passed.\n";
    return 0;
}
