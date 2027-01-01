#include "hypr3d/render.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

using namespace hypr3d;
using namespace hypr3d::MeshKernel;

namespace {

SceneObject makeObject(const std::string& name, Mesh mesh, Material mat) {
    SceneObject object;
    object.name = name;
    if (mesh.materials.empty()) {
        mesh.materials.push_back(mat);
    } else {
        mesh.materials[0] = mat;
    }
    for (auto& face : mesh.faces) face.material_slot = 0;
    object.mesh = std::move(mesh);
    return object;
}

Render::Image renderDoc(const Document& doc, const Render::Options& options) {
    Render::Result result = Render::renderDocument(doc, options);
    if (!result.ok) {
        std::cerr << "render failed: " << result.error << "\n";
    }
    assert(result.ok);
    return result.image;
}

void pixelAt(const Render::Image& image, int x, int y, int out[4]) {
    const std::size_t idx =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
         static_cast<std::size_t>(x)) * 4;
    for (int k = 0; k < 4; ++k) out[k] = image.rgba[idx + static_cast<std::size_t>(k)];
}

void testEmissiveMaterial() {
    Material emissive;
    emissive.name = "emissive";
    emissive.base_color = {0.0, 0.0, 0.0};
    emissive.emissive = {1.0, 0.5, 0.0};
    emissive.roughness = 1.0;
    Document lit;
    lit.objects["glow"] = makeObject("glow", makeBox(2, 2, 2), emissive);

    Material dark = emissive;
    dark.emissive = {0.0, 0.0, 0.0};
    Document plain;
    plain.objects["glow"] = makeObject("glow", makeBox(2, 2, 2), dark);

    Render::Options options;
    options.width = 64;
    options.height = 64;
    options.view = "front";
    options.background = "studio";
    const Render::Image glow = renderDoc(lit, options);
    const Render::Image flat = renderDoc(plain, options);
    int g[4], f[4];
    pixelAt(glow, 32, 32, g);
    pixelAt(flat, 32, 32, f);
    // Emissive should make the face clearly bright regardless of lighting.
    assert(g[0] > 220);
    assert(g[1] > 100 && g[1] < 160);
    assert(f[0] < 170);
    assert(g[0] > f[0] + 50);
}

void testAlphaBlendingAndTransparency() {
    Material blue;
    blue.name = "glass";
    blue.base_color = {0.0, 0.0, 1.0};
    blue.alpha = 0.5;
    blue.roughness = 1.0;
    Material red;
    red.name = "paint";
    red.base_color = {1.0, 0.0, 0.0};
    red.roughness = 1.0;

    Document doc;
    doc.objects["glass"] = makeObject("glass", makeBox(2, 2, 2), blue);
    SceneObject back = makeObject("back", makeBox(2, 2, 2), red);
    moveMesh(back.mesh, {0.0, 1.0, 0.0});
    doc.objects["back"] = back;

    Render::Options options;
    options.width = 64;
    options.height = 64;
    options.view = "front";
    options.background = "studio";
    const Render::Image image = renderDoc(doc, options);
    int c[4];
    pixelAt(image, 20, 32, c);
    // Front blue glass blends with the opaque red box behind it.
    assert(c[0] > 60);
    assert(c[2] > 60);
    assert(c[3] == 255);

    // Transparent non-blended render: alpha channel reflects material alpha.
    Document onlyGlass;
    onlyGlass.objects["glass"] = makeObject("glass", makePlane(2, 2, 1, 1), blue);
    Render::Options alphaOptions = options;
    alphaOptions.transparent = true;
    alphaOptions.view = "top";
    const Render::Image alphaImage = renderDoc(onlyGlass, alphaOptions);
    int centre[4], corner[4];
    pixelAt(alphaImage, 20, 32, centre);
    pixelAt(alphaImage, 1, 1, corner);
    assert(centre[3] > 90 && centre[3] < 170);
    assert(centre[2] > 80);
    assert(corner[3] == 0);
}

void testPerspectiveFraming() {
    Material mat;
    mat.name = "clay";
    Document doc;
    doc.objects["cube"] = makeObject("cube", makeBox(2, 2, 2), mat);

    Render::Options options;
    options.width = 128;
    options.height = 128;
    options.view = "iso";
    options.transparent = true;
    options.perspective = true;
    const Render::Image image = renderDoc(doc, options);
    int minX = 128, maxX = -1, minY = 128, maxY = -1;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const int a = image.rgba[(static_cast<std::size_t>(y) * image.width +
                                      static_cast<std::size_t>(x)) * 4 + 3];
            if (a > 0) {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }
    }
    assert(maxX >= minX && maxY >= minY);
    // The framed object should occupy most of the viewport without clipping.
    assert(minX >= 1 && minY >= 1 && maxX <= 126 && maxY <= 126);
    const int spanX = maxX - minX + 1;
    const int spanY = maxY - minY + 1;
    assert(std::max(spanX, spanY) >= 80);
    assert(std::max(spanX, spanY) <= 120);
}

}  // namespace

int main() {
    testEmissiveMaterial();
    testAlphaBlendingAndTransparency();
    testPerspectiveFraming();
    std::cout << "Render tests passed.\n";
    return 0;
}
