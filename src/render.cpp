#include "hypr3d/render.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <zlib.h>

namespace hypr3d::Render {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Rgb {
    double r = 0.0, g = 0.0, b = 0.0;
};

struct Triangle {
    Vec3 p[3];
    Vec3 n[3];
    Vec2 uv[3];
    Rgb color;
    int material_slot = 0;
    std::string object;
};

struct DrawItem {
    Vec3 p;
    Vec3 n;
    Vec2 uv;
    Rgb color;
    int material_slot = 0;
    std::string object;
};

struct ViewDef {
    Vec3 right;
    Vec3 up;
    Vec3 forward; // toward camera
};

uint32_t crc32(const uint8_t* data, std::size_t length) {
    static std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
            t[n] = c;
        }
        return t;
    }();
    uint32_t c = 0xffffffffu;
    for (std::size_t i = 0; i < length; ++i) c = table[(c ^ data[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

void appendBe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
    out.push_back(static_cast<uint8_t>(v & 0xff));
}

void appendChunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& data) {
    appendBe32(out, static_cast<uint32_t>(data.size()));
    const std::size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    const uint32_t crc = crc32(out.data() + start, out.size() - start);
    appendBe32(out, crc);
}

Vec3 normalizedOr(const Vec3& v, const Vec3& fallback) {
    const Vec3 n = v.normalized();
    return n.lengthSquared() > 1e-12 ? n : fallback;
}

ViewDef viewDef(const std::string& view) {
    const Vec3 z{0, 0, 1};
    const Vec3 y{0, 1, 0};
    const Vec3 x{1, 0, 0};
    if (view == "front") return {x, z, normalizedOr(Vec3{0, -1, 0}, y)};
    if (view == "back") return {Vec3{-1, 0, 0}, z, normalizedOr(Vec3{0, 1, 0}, y)};
    if (view == "right") return {Vec3{0, 1, 0}, z, normalizedOr(Vec3{1, 0, 0}, x)};
    if (view == "left") return {Vec3{0, -1, 0}, z, normalizedOr(Vec3{-1, 0, 0}, x)};
    if (view == "top") return {x, y, z};
    if (view == "bottom") return {x, Vec3{0, -1, 0}, Vec3{0, 0, -1}};
    // iso
    const Vec3 forward = normalizedOr(Vec3{1, -1, 1}, Vec3{1, 1, 1});
    const Vec3 right = normalizedOr(Vec3{0, 0, 1}.cross(forward), x);
    const Vec3 up = normalizedOr(forward.cross(right), z);
    return {right, up, forward};
}

void collectTriangles(const Document& doc, const Options& options, std::vector<Triangle>& triangles,
                      Vec3& boundsMin, Vec3& boundsMax, bool& hasAny) {
    auto addMesh = [&](const std::string& name, const MeshKernel::Mesh& mesh) {
        if (mesh.positions.empty() || mesh.faces.empty()) return;
        const auto normals = MeshKernel::computeCornerNormals(mesh);
        const std::size_t faceCount = mesh.faces.size();
        for (std::size_t fi = 0; fi < faceCount; ++fi) {
            const auto& face = mesh.faces[fi];
            if (face.vertices.size() < 3) continue;
            Rgb color{0.74, 0.78, 0.84};
            int slot = 0;
            if (!mesh.materials.empty()) {
                slot = std::clamp(face.material_slot, 0, static_cast<int>(mesh.materials.size()) - 1);
                const auto& mat = mesh.materials[slot];
                color = {mat.base_color.x, mat.base_color.y, mat.base_color.z};
            }
            auto getUv = [&](std::size_t corner) -> Vec2 {
                if (corner < face.uvs.size()) return face.uvs[corner];
                if (!face.uvs.empty()) return face.uvs[corner % face.uvs.size()];
                return {0.0, 0.0};
            };
            for (std::size_t c = 1; c + 1 < face.vertices.size(); ++c) {
                const std::size_t corners[3] = {0, c, c + 1};
                Triangle tri;
                tri.color = color;
                tri.material_slot = face.material_slot;
                tri.object = name;
                bool valid = true;
                for (int k = 0; k < 3; ++k) {
                    const int vi = face.vertices[corners[k]];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= mesh.positions.size()) { valid = false; break; }
                    tri.p[k] = mesh.positions[static_cast<std::size_t>(vi)];
                    tri.n[k] = normals[fi].empty() ? Vec3{0, 0, 1} : normals[fi][std::min(corners[k], normals[fi].size() - 1)];
                    tri.uv[k] = getUv(corners[k]);
                    if (!hasAny) { boundsMin = tri.p[k]; boundsMax = tri.p[k]; hasAny = true; }
                    else {
                        boundsMin.x = std::min(boundsMin.x, tri.p[k].x); boundsMin.y = std::min(boundsMin.y, tri.p[k].y); boundsMin.z = std::min(boundsMin.z, tri.p[k].z);
                        boundsMax.x = std::max(boundsMax.x, tri.p[k].x); boundsMax.y = std::max(boundsMax.y, tri.p[k].y); boundsMax.z = std::max(boundsMax.z, tri.p[k].z);
                    }
                }
                if (valid) triangles.push_back(tri);
            }
        }
    };
    const bool filterObjects = !options.objects.empty();
    std::set<std::string> wanted(options.objects.begin(), options.objects.end());
    for (const auto& [name, object] : doc.objects) {
        if (!object.visible) continue;
        if (filterObjects && wanted.count(name) == 0) continue;
        // Collision proxies and lower-detail LODs should only appear when
        // explicitly requested with --target; default previews show the base mesh.
        if (!filterObjects && (object.collision || object.lod_level > 0)) continue;
        MeshKernel::Mesh mesh = evaluatedMesh(object);
        if (mesh.faces.empty()) mesh = object.mesh;
        addMesh(name, mesh);
    }
}

void writePixel(Image& image, int x, int y, Rgb c, bool transparent, double alpha = 1.0) {
    if (x < 0 || y < 0 || x >= image.width || y >= image.height) return;
    auto clampByte = [](double v) -> uint8_t {
        if (!std::isfinite(v)) return 0;
        return static_cast<uint8_t>(std::clamp(v, 0.0, 1.0) * 255.0 + 0.5);
    };
    const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4;
    image.rgba[idx + 0] = clampByte(c.r);
    image.rgba[idx + 1] = clampByte(c.g);
    image.rgba[idx + 2] = clampByte(c.b);
    image.rgba[idx + 3] = transparent ? clampByte(alpha) : 255;
}

void drawLine(Image& image, int x0, int y0, int x1, int y1, Rgb color) {
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int guard = 0;
    while (guard++ < 100000) {
        writePixel(image, x0, y0, color, false);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

struct Pane {
    int x0, y0, width, height;
};

void renderView(Image& image, const Pane& pane, const ViewDef& vd,
                const std::vector<Triangle>& triangles, const Vec3& boundsMin,
                const Vec3& boundsMax, const Options& options, const std::string& mode) {
    (void)boundsMin;
    (void)boundsMax;
    int w = pane.width, h = pane.height;
    if (w <= 0 || h <= 0) return;
    const bool studio = options.background == "studio";
    Rgb background{0.09, 0.11, 0.14};
    if (mode == "clay") background = {0.18, 0.18, 0.19};
    if (mode == "wire") background = {0.02, 0.03, 0.05};
    if (mode == "uv") background = {0.05, 0.05, 0.12};
    if (mode == "normals") background = {0.15, 0.12, 0.20};
    if (mode == "material_id") background = {0.04, 0.04, 0.04};
    if (mode == "section") background = {0.10, 0.10, 0.12};
    if (studio) {
        background = {0.90, 0.92, 0.95};
        if (mode == "clay") background = {0.93, 0.93, 0.91};
        if (mode == "wire") background = {0.96, 0.97, 0.99};
        if (mode == "uv") background = {0.88, 0.90, 0.96};
        if (mode == "normals") background = {0.90, 0.88, 0.95};
        if (mode == "material_id") background = {0.94, 0.94, 0.94};
        if (mode == "section") background = {0.91, 0.92, 0.94};
    }

    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            Rgb bg = background;
            if (studio && (mode == "shaded" || mode == "section")) {
                const double t = h > 1 ? static_cast<double>(y) / static_cast<double>(h - 1) : 0.0;
                const double shade = 1.0 - 0.12 * t;
                bg = {background.r * shade, background.g * shade, background.b * shade};
            }
            writePixel(image, pane.x0 + x, pane.y0 + y, bg, options.transparent, 0.0);
        }

    // Bounds in view space
    double minU = std::numeric_limits<double>::infinity(), maxU = -std::numeric_limits<double>::infinity();
    double minV = std::numeric_limits<double>::infinity(), maxV = -std::numeric_limits<double>::infinity();
    double minW = std::numeric_limits<double>::infinity(), maxW = -std::numeric_limits<double>::infinity();
    auto consider = [&](const Vec3& p) {
        const double u = p.dot(vd.right), v = p.dot(vd.up), wv = p.dot(vd.forward);
        minU = std::min(minU, u); maxU = std::max(maxU, u);
        minV = std::min(minV, v); maxV = std::max(maxV, v);
        minW = std::min(minW, wv); maxW = std::max(maxW, wv);
    };
    // use triangle vertices only so exact bounds cover geometry
    for (const auto& t : triangles)
        for (int k = 0; k < 3; ++k) consider(t.p[k]);
    if (!std::isfinite(minU)) return;
    double spanU = std::max(maxU - minU, 1e-4), spanV = std::max(maxV - minV, 1e-4);
    double centerU = (minU + maxU) * 0.5, centerV = (minV + maxV) * 0.5;
    const double margin = 1.18;
    const double scale = std::min(static_cast<double>(w) / (spanU * margin), static_cast<double>(h) / (spanV * margin));
    const double centerW = (minW + maxW) * 0.5;

    if (studio && !options.transparent) {
        // Soft contact shadow anchored under the projected bounding box.
        const double sxMin = w * 0.5 + (minU - centerU) * scale;
        const double sxMax = w * 0.5 + (maxU - centerU) * scale;
        const double syMin = h * 0.5 - (maxV - centerV) * scale;
        const double syMax = h * 0.5 - (minV - centerV) * scale;
        const double cx = (sxMin + sxMax) * 0.5;
        const double cy = syMax - (syMax - syMin) * 0.04;
        const double rx = std::max(4.0, (sxMax - sxMin) * 0.46);
        const double ry = std::max(3.0, (syMax - syMin) * 0.09);
        const int x0 = std::max(0, static_cast<int>(std::floor(cx - rx)));
        const int x1 = std::min(w - 1, static_cast<int>(std::ceil(cx + rx)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy - ry * 2.0)));
        const int y1 = std::min(h - 1, static_cast<int>(std::ceil(cy + ry * 2.0)));
        for (int yy = y0; yy <= y1; ++yy) {
            for (int xx = x0; xx <= x1; ++xx) {
                const double dx = (xx + 0.5 - cx) / rx;
                const double dy = (yy + 0.5 - cy) / ry;
                const double d = dx * dx + dy * dy;
                if (d >= 1.0) continue;
                const double strength = 0.26 * (1.0 - d) * (1.0 - d);
                const std::size_t idx = (static_cast<std::size_t>(pane.y0 + yy) * image.width +
                                         static_cast<std::size_t>(pane.x0 + xx)) * 4;
                for (int c = 0; c < 3; ++c) {
                    image.rgba[idx + static_cast<std::size_t>(c)] = static_cast<uint8_t>(
                        std::clamp(image.rgba[idx + static_cast<std::size_t>(c)] * (1.0 - strength), 0.0, 255.0));
                }
            }
        }
    }

    auto project = [&](const Vec3& p, double& sx, double& sy, double& depth) {
        const double u = p.dot(vd.right) - centerU;
        const double v = p.dot(vd.up) - centerV;
        const double wv = p.dot(vd.forward);
        double factor = scale;
        if (options.perspective) {
            const double distance = std::max((maxW - minW) * 2.0 + 1.0, 1.0);
            const double f = 1.0 / std::tan(std::max(5.0, std::min(120.0, options.fov)) * kPi / 360.0);
            const double radius = std::max(spanU, spanV) * 0.5 * margin;
            const double denom = std::max(0.1, distance - (wv - centerW));
            factor = static_cast<double>(std::min(w, h)) * 0.5 * f * radius * 2.0 / denom;
        }
        sx = w * 0.5 + u * factor;
        sy = h * 0.5 - v * factor;
        depth = wv;
    };

    // depth buffer, initialized to -inf (camera is +forward). We want larger depth closer? camera at +forward.
    std::vector<float> zbuf(static_cast<std::size_t>(w) * h, -std::numeric_limits<float>::infinity());
    std::vector<uint8_t> covered(static_cast<std::size_t>(w) * h, 0);

    // view-space light direction relative to camera
    const Vec3 lightDir = normalizedOr(vd.forward + vd.up * 0.45 + vd.right * -0.35, vd.forward);

    for (const auto& tri : triangles) {
        // section clipping: keep points with z <= sectionHeight
        std::vector<DrawItem> poly;
        const char sectionAxis = options.section_axis;
        const double sectionZ = options.section_pos;
        for (int k = 0; k < 3; ++k) {
            poly.push_back({tri.p[k], tri.n[k], tri.uv[k], tri.color, tri.material_slot, tri.object});
        }
        if (mode == "section") {
            std::vector<DrawItem> clipped;
            for (std::size_t i = 0; i < poly.size(); ++i) {
                const DrawItem& a = poly[i];
                const DrawItem& b = poly[(i + 1) % poly.size()];
                auto axisValue = [&](const Vec3& p) {
                    return sectionAxis == 'y' ? p.y : (sectionAxis == 'z' ? p.z : p.x);
                };
                const double da = sectionZ - axisValue(a.p), db = sectionZ - axisValue(b.p);
                const bool ina = da >= 0.0, inb = db >= 0.0;
                if (ina) clipped.push_back(a);
                if (ina != inb) {
                    const double tt = da / (da - db);
                    DrawItem ip;
                    ip.p = a.p * (1.0 - tt) + b.p * tt;
                    ip.n = normalizedOr(a.n * (1.0 - tt) + b.n * tt, a.n);
                    ip.uv = a.uv * (1.0 - tt) + b.uv * tt;
                    ip.color = a.color; ip.material_slot = a.material_slot; ip.object = a.object;
                    clipped.push_back(ip);
                }
            }
            poly = std::move(clipped);
        }
        if (poly.size() < 3) continue;

        // Wire mode: draw face/tri edges
        if (mode == "wire") {
            for (std::size_t i = 0; i < poly.size(); ++i) {
                double x1, y1, d1, x2, y2, d2;
                project(poly[i].p, x1, y1, d1);
                project(poly[(i + 1) % poly.size()].p, x2, y2, d2);
                const int ix1 = static_cast<int>(std::lround(pane.x0 + x1));
                const int iy1 = static_cast<int>(std::lround(pane.y0 + y1));
                const int ix2 = static_cast<int>(std::lround(pane.x0 + x2));
                const int iy2 = static_cast<int>(std::lround(pane.y0 + y2));
                drawLine(image, ix1, iy1, ix2, iy2, {0.85, 0.92, 1.0});
            }
            continue;
        }

        // Rasterize triangle fan of polygon with barycentric interpolation
        for (std::size_t fi = 1; fi + 1 < poly.size(); ++fi) {
            const DrawItem& a = poly[0];
            const DrawItem& b = poly[fi];
            const DrawItem& c = poly[fi + 1];
            double ax, ay, ad, bx, by, bd, cx, cy, cd;
            project(a.p, ax, ay, ad);
            project(b.p, bx, by, bd);
            project(c.p, cx, cy, cd);
            const double area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
            if (std::abs(area) < 1e-9) continue;
            int minX = static_cast<int>(std::floor(std::min({ax, bx, cx})));
            int maxX = static_cast<int>(std::ceil(std::max({ax, bx, cx})));
            int minY = static_cast<int>(std::floor(std::min({ay, by, cy})));
            int maxY = static_cast<int>(std::ceil(std::max({ay, by, cy})));
            minX = std::max(0, minX); maxX = std::min(w - 1, maxX);
            minY = std::max(0, minY); maxY = std::min(h - 1, maxY);
            for (int py = minY; py <= maxY; ++py) {
                for (int px = minX; px <= maxX; ++px) {
                    const double x = px + 0.5, y = py + 0.5;
                    const double w0 = ((bx - x) * (cy - y) - (by - y) * (cx - x)) / area;
                    const double w1 = ((cx - x) * (ay - y) - (cy - y) * (ax - x)) / area;
                    const double w2 = 1.0 - w0 - w1;
                    if (w0 < -1e-6 || w1 < -1e-6 || w2 < -1e-6) continue;
                    const double depth = w0 * ad + w1 * bd + w2 * cd;
                    const std::size_t zi = static_cast<std::size_t>(py) * h + static_cast<std::size_t>(px);
                    // larger depth means closer to camera
                    if (depth <= zbuf[zi]) continue;
                    zbuf[zi] = static_cast<float>(depth);
                    covered[zi] = 1;
                    const Vec3 n = options.smooth
                        ? normalizedOr(a.n * w0 + b.n * w1 + c.n * w2, vd.forward)
                        : normalizedOr((b.p - a.p).cross(c.p - a.p), vd.forward);
                    const Vec3 p = a.p * w0 + b.p * w1 + c.p * w2;
                    const Vec2 uv = a.uv * w0 + b.uv * w1 + c.uv * w2;
                    Rgb color = a.color;
                    if (mode == "shaded" || mode == "section") {
                        const double diffuse = std::max(0.0, n.dot(lightDir));
                        double shade = 0.28 + 0.72 * diffuse;
                        if (mode == "section") color = {0.68, 0.72, 0.78};
                        if (options.transparent) {
                            // write semi-transparent for materials with alpha < 1
                            color = {color.r * shade, color.g * shade, color.b * shade};
                            writePixel(image, pane.x0 + px, pane.y0 + py, color, true, 0.85);
                        } else {
                            color = {color.r * shade, color.g * shade, color.b * shade};
                            writePixel(image, pane.x0 + px, pane.y0 + py, color, false);
                        }
                    } else if (mode == "clay") {
                        const double diffuse = std::max(0.0, n.dot(lightDir));
                        const double shade = 0.22 + 0.78 * diffuse;
                        color = {0.72 * shade, 0.71 * shade, 0.69 * shade};
                        writePixel(image, pane.x0 + px, pane.y0 + py, color, options.transparent, 1.0);
                    } else if (mode == "uv") {
                        const int cx = static_cast<int>(std::floor(uv.x * 8.0));
                        const int cy = static_cast<int>(std::floor(uv.y * 8.0));
                        const bool light = ((cx + cy) & 1) == 0;
                        color = light ? Rgb{0.94, 0.80, 0.32} : Rgb{0.18, 0.22, 0.42};
                        writePixel(image, pane.x0 + px, pane.y0 + py, color, false);
                    } else if (mode == "normals") {
                        const Vec3 sn = normalizedOr(n, Vec3{0, 0, 1});
                        color = {sn.x * 0.5 + 0.5, sn.y * 0.5 + 0.5, sn.z * 0.5 + 0.5};
                        writePixel(image, pane.x0 + px, pane.y0 + py, color, false);
                    } else if (mode == "material_id") {
                        const int slot = std::max(0, a.material_slot);
                        const double hh = std::fmod(slot * 0.137 + 0.11, 1.0);
                        color = {0.25 + 0.65 * std::fmod(hh * 3.0, 1.0),
                                 0.25 + 0.65 * std::fmod(hh * 7.0 + 0.3, 1.0),
                                 0.25 + 0.65 * std::fmod(hh * 11.0 + 0.6, 1.0)};
                        std::hash<std::string> hasher;
                        const std::size_t oh = hasher(a.object);
                        color.r = std::clamp(color.r + ((oh & 0xff) / 255.0 - 0.5) * 0.08, 0.0, 1.0);
                        color.g = std::clamp(color.g + (((oh >> 8) & 0xff) / 255.0 - 0.5) * 0.08, 0.0, 1.0);
                        color.b = std::clamp(color.b + (((oh >> 16) & 0xff) / 255.0 - 0.5) * 0.08, 0.0, 1.0);
                        (void)p;
                        writePixel(image, pane.x0 + px, pane.y0 + py, color, false);
                    }
                }
            }
        }
    }
}

bool validView(const std::string& v) {
    return v == "front" || v == "back" || v == "left" || v == "right" || v == "top" ||
           v == "bottom" || v == "iso" || v == "quad";
}

bool validMode(const std::string& m) {
    return m == "shaded" || m == "clay" || m == "wire" || m == "uv" ||
           m == "normals" || m == "material_id" || m == "section";
}

}  // namespace

std::vector<uint8_t> encodePng(const Image& image) {
    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    std::vector<uint8_t> ihdr;
    appendBe32(ihdr, static_cast<uint32_t>(image.width));
    appendBe32(ihdr, static_cast<uint32_t>(image.height));
    ihdr.push_back(8); // bit depth
    ihdr.push_back(6); // RGBA
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    appendChunk(out, "IHDR", ihdr);

    std::vector<uint8_t> raw;
    raw.reserve(static_cast<std::size_t>(image.height) * (1 + static_cast<std::size_t>(image.width) * 4));
    for (int y = 0; y < image.height; ++y) {
        raw.push_back(1); // Sub filter compresses shaded/gradient renders well
        uint8_t left[4] = {0, 0, 0, 0};
        const std::size_t rowStart = static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) * 4;
        for (int x = 0; x < image.width; ++x) {
            const std::size_t idx = rowStart + static_cast<std::size_t>(x) * 4;
            uint8_t px[4];
            if (idx + 3 < image.rgba.size()) {
                for (int c = 0; c < 4; ++c) px[c] = image.rgba[idx + static_cast<std::size_t>(c)];
            } else {
                px[0] = 0; px[1] = 0; px[2] = 0; px[3] = 255;
            }
            for (int c = 0; c < 4; ++c) {
                raw.push_back(static_cast<uint8_t>(px[c] - left[c]));
                left[c] = px[c];
            }
        }
    }
    uLongf compressedSize = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> zlib(compressedSize);
    if (compress2(zlib.data(), &compressedSize, raw.data(), static_cast<uLong>(raw.size()), 6) != Z_OK) {
        zlib = {0x78, 0x01, 0x01, 0x00, 0x00, 0xff, 0xff};
    }
    zlib.resize(compressedSize);
    appendChunk(out, "IDAT", zlib);
    appendChunk(out, "IEND", {});
    return out;
}

bool decodePng(const std::vector<uint8_t>& bytes, Image& out, std::string& error) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    if (bytes.size() < 8 || !std::equal(bytes.begin(), bytes.begin() + 8, sig)) {
        error = "not a PNG file";
        return false;
    }
    std::size_t pos = 8;
    int width = 0, height = 0, bitDepth = 0, colorType = 0;
    std::vector<uint8_t> idat;
    while (pos + 12 <= bytes.size()) {
        auto read32 = [&]() -> uint32_t {
            uint32_t v = (static_cast<uint32_t>(bytes[pos]) << 24) | (static_cast<uint32_t>(bytes[pos + 1]) << 16) |
                         (static_cast<uint32_t>(bytes[pos + 2]) << 8) | bytes[pos + 3];
            pos += 4;
            return v;
        };
        const uint32_t length = read32();
        if (pos + 4 + length + 4 > bytes.size()) { error = "truncated PNG chunk"; return false; }
        const std::string type(reinterpret_cast<const char*>(bytes.data() + pos), 4);
        pos += 4;
        if (type == "IHDR") {
            if (length < 13) { error = "invalid IHDR"; return false; }
            width = static_cast<int>(read32()); height = static_cast<int>(read32());
            bitDepth = bytes[pos]; colorType = bytes[pos + 1];
            pos += length;
        } else if (type == "IDAT") {
            idat.insert(idat.end(), bytes.begin() + static_cast<std::ptrdiff_t>(pos),
                        bytes.begin() + static_cast<std::ptrdiff_t>(pos + length));
            pos += length;
        } else {
            pos += length;
        }
        const uint32_t crc = read32(); (void)crc;
        if (type == "IEND") break;
    }
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) { error = "invalid PNG dimensions"; return false; }
    if (bitDepth != 8 || (colorType != 2 && colorType != 6)) { error = "unsupported PNG format"; return false; }
    if (idat.size() < 6) { error = "missing IDAT"; return false; }
    if ((idat[0] & 0x0f) != 8) { error = "unsupported zlib compression"; return false; }
    const int channelsOut = colorType == 6 ? 4 : 3;
    const std::size_t strideOut = static_cast<std::size_t>(width) * static_cast<std::size_t>(channelsOut) + 1;
    const std::size_t expectedRaw = strideOut * static_cast<std::size_t>(height);
    std::vector<uint8_t> raw;
    raw.resize(expectedRaw);
    uLongf rawSize = static_cast<uLongf>(raw.size());
    const int zr = uncompress(raw.data(), &rawSize, idat.data(), static_cast<uLong>(idat.size()));
    if (zr != Z_OK || rawSize != expectedRaw) {
        error = "corrupt zlib data";
        return false;
    }
    const int channels = channelsOut;
    const std::size_t stride = static_cast<std::size_t>(width) * channels + 1;
    if (raw.size() < stride * static_cast<std::size_t>(height)) { error = "PNG pixel data too short"; return false; }
    std::vector<uint8_t> unfiltered(raw.size(), 0);
    for (int y = 0; y < height; ++y) {
        const uint8_t filter = raw[static_cast<std::size_t>(y) * stride];
        const uint8_t* src = raw.data() + static_cast<std::size_t>(y) * stride + 1;
        uint8_t* dst = unfiltered.data() + static_cast<std::size_t>(y) * stride + 1;
        const uint8_t* prev = y > 0 ? unfiltered.data() + static_cast<std::size_t>(y - 1) * stride + 1 : nullptr;
        for (std::size_t i = 0; i < static_cast<std::size_t>(width) * channels; ++i) {
            const int a = i >= static_cast<std::size_t>(channels) ? dst[i - channels] : 0;
            const int b = prev ? prev[i] : 0;
            const int c = (prev && i >= static_cast<std::size_t>(channels)) ? prev[i - channels] : 0;
            int predictor = 0;
            if (filter == 1) predictor = a;
            else if (filter == 2) predictor = b;
            else if (filter == 3) predictor = (a + b) / 2;
            else if (filter == 4) {
                const int p = a + b - c;
                const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                predictor = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
            } else if (filter != 0) {
                error = "unsupported PNG filter";
                return false;
            }
            dst[i] = static_cast<uint8_t>((static_cast<int>(src[i]) + predictor) & 0xff);
        }
    }
    out.width = width; out.height = height;
    out.rgba.assign(static_cast<std::size_t>(width) * height * 4, 255);
    for (int y = 0; y < height; ++y) {
        const uint8_t* row = unfiltered.data() + static_cast<std::size_t>(y) * stride + 1;
        for (int x = 0; x < width; ++x) {
            const std::size_t di = (static_cast<std::size_t>(y) * width + x) * 4;
            const uint8_t* px = row + static_cast<std::size_t>(x) * channels;
            out.rgba[di] = px[0]; out.rgba[di + 1] = px[1]; out.rgba[di + 2] = px[2];
            out.rgba[di + 3] = channels == 4 ? px[3] : 255;
        }
    }
    return true;
}

Result renderDocument(const Document& doc, const Options& options) {
    Result result;
    result.view = options.view;
    result.mode = options.mode;
    if (options.width < 16 || options.height < 16 || options.width > 4096 || options.height > 4096) {
        result.error = "width and height must be between 16 and 4096";
        return result;
    }
    if (!validView(options.view)) { result.error = "unknown view '" + options.view + "'"; return result; }
    if (!validMode(options.mode)) { result.error = "unknown mode '" + options.mode + "'"; return result; }
    if (!options.target.empty() && options.objects.empty() && doc.objects.count(options.target) == 0) {
        result.error = "target object '" + options.target + "' does not exist";
        return result;
    }
    if (options.background != "dark" && options.background != "studio") {
        result.error = "unknown background '" + options.background + "'";
        return result;
    }
    for (const auto& name : options.objects) {
        if (doc.objects.count(name) == 0) { result.error = "object '" + name + "' does not exist"; return result; }
    }
    std::vector<Triangle> triangles;
    Vec3 bmin{}, bmax{};
    bool hasAny = false;
    collectTriangles(doc, options, triangles, bmin, bmax, hasAny);
    if (!hasAny) { result.error = "no visible geometry to render"; return result; }

    if (options.section_axis != 'x' && options.section_axis != 'y' && options.section_axis != 'z') {
        result.error = "section_axis must be x, y, or z";
        return result;
    }

    result.image.width = options.width;
    result.image.height = options.height;
    result.image.rgba.assign(static_cast<std::size_t>(options.width) * options.height * 4, 0);

    Options effective = options;
    if (effective.view == "quad") {
        const int halfW = effective.width / 2, halfH = effective.height / 2;
        std::vector<Pane> panes = {{0, 0, halfW, halfH}, {halfW, 0, effective.width - halfW, halfH},
                                   {0, halfH, halfW, effective.height - halfH},
                                   {halfW, halfH, effective.width - halfW, effective.height - halfH}};
        const char* names[4] = {"front", "top", "right", "iso"};
        for (int i = 0; i < 4; ++i) renderView(result.image, panes[i], viewDef(names[i]), triangles, bmin, bmax, effective, effective.mode);
    } else {
        renderView(result.image, {0, 0, effective.width, effective.height}, viewDef(effective.view), triangles, bmin, bmax, effective, effective.mode);
    }
    result.png = encodePng(result.image);
    result.ok = true;
    return result;
}

Result renderMesh(const MeshKernel::Mesh& mesh, const Options& options) {
    Document doc;
    SceneObject object;
    object.name = "mesh";
    object.mesh = mesh;
    doc.objects["mesh"] = object;
    return renderDocument(doc, options);
}

}  // namespace hypr3d::Render
