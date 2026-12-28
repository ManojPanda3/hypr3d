#include "hypr3d/viewer.hpp"

#include "hypr3d/render.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace hypr3d::Viewer {
namespace {

struct ViewerVertex {
    Vec3 position;
    Vec3 normal;
    Vec3 color;
};

std::string escapeHtml(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (char c : input) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c; break;
        }
    }
    return out;
}

Vec3 normalizedOr(const Vec3& value, const Vec3& fallback) {
    const double length = value.length();
    if (!std::isfinite(length) || length < 1e-12) return fallback;
    return {value.x / length, value.y / length, value.z / length};
}

std::string base64(const std::string& bytes) {
    static const char* alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((bytes.size() + 2) / 3) * 4);
    std::size_t i = 0;
    while (i + 3 <= bytes.size()) {
        const unsigned int value =
            (static_cast<unsigned char>(bytes[i]) << 16) |
            (static_cast<unsigned char>(bytes[i + 1]) << 8) |
            static_cast<unsigned char>(bytes[i + 2]);
        out += alphabet[(value >> 18) & 63];
        out += alphabet[(value >> 12) & 63];
        out += alphabet[(value >> 6) & 63];
        out += alphabet[value & 63];
        i += 3;
    }
    const std::size_t remaining = bytes.size() - i;
    if (remaining == 1) {
        const unsigned int value = static_cast<unsigned char>(bytes[i]) << 16;
        out += alphabet[(value >> 18) & 63];
        out += alphabet[(value >> 12) & 63];
        out += "==";
    } else if (remaining == 2) {
        const unsigned int value =
            (static_cast<unsigned char>(bytes[i]) << 16) |
            (static_cast<unsigned char>(bytes[i + 1]) << 8);
        out += alphabet[(value >> 18) & 63];
        out += alphabet[(value >> 12) & 63];
        out += alphabet[(value >> 6) & 63];
        out += '=';
    }
    return out;
}

std::vector<ViewerVertex> collectViewerVertices(const Document& doc) {
    std::vector<ViewerVertex> vertices;
    for (const auto& [name, object] : doc.objects) {
        (void)name;
        if (!object.visible) continue;
        // The interactive viewer shows renderable base meshes; collision proxies
        // and lower-detail LODs are engine data, not part of the visible asset.
        if (object.collision || object.lod_level > 0) continue;
        MeshKernel::Mesh mesh = evaluatedMesh(object);
        if (mesh.faces.empty()) mesh = object.mesh;
        const auto cornerNormals = MeshKernel::computeCornerNormals(mesh);
        for (std::size_t fi = 0; fi < mesh.faces.size(); ++fi) {
            const MeshKernel::Face& face = mesh.faces[fi];
            if (face.vertices.size() < 3) continue;
            Vec3 color{0.8, 0.8, 0.8};
            if (face.material_slot >= 0 &&
                static_cast<std::size_t>(face.material_slot) < mesh.materials.size()) {
                color = mesh.materials[static_cast<std::size_t>(face.material_slot)].base_color;
            }
            color = {std::clamp(color.x, 0.0, 1.0), std::clamp(color.y, 0.0, 1.0),
                     std::clamp(color.z, 0.0, 1.0)};
            for (std::size_t c = 1; c + 1 < face.vertices.size(); ++c) {
                const std::size_t corners[3] = {0, c, c + 1};
                for (int k = 0; k < 3; ++k) {
                    const int vi = face.vertices[corners[k]];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= mesh.positions.size()) continue;
                    const auto& normals = cornerNormals[fi];
                    Vec3 normal{0, 0, 1};
                    if (!normals.empty()) {
                        normal = normals[std::min(corners[k], normals.size() - 1)];
                    }
                    vertices.push_back({mesh.positions[static_cast<std::size_t>(vi)],
                                        normalizedOr(normal, {0, 0, 1}), color});
                }
            }
        }
    }
    return vertices;
}

void appendNumber(std::ostringstream& out, double value) {
    if (!std::isfinite(value)) value = 0.0;
    out << value;
}

}  // namespace

std::string standaloneHtml(const Document& doc, const std::string& title, int previewSize) {
    std::vector<ViewerVertex> vertices = collectViewerVertices(doc);
    Vec3 center{0, 0, 0};
    double maxExtent = 1.0;
    if (!vertices.empty()) {
        Vec3 bmin = vertices.front().position;
        Vec3 bmax = bmin;
        for (const auto& v : vertices) {
            bmin.x = std::min(bmin.x, v.position.x); bmin.y = std::min(bmin.y, v.position.y);
            bmin.z = std::min(bmin.z, v.position.z);
            bmax.x = std::max(bmax.x, v.position.x); bmax.y = std::max(bmax.y, v.position.y);
            bmax.z = std::max(bmax.z, v.position.z);
        }
        center = {(bmin.x + bmax.x) * 0.5, (bmin.y + bmax.y) * 0.5, (bmin.z + bmax.z) * 0.5};
        maxExtent = std::max({bmax.x - bmin.x, bmax.y - bmin.y, bmax.z - bmin.z, 1e-6});
    }
    const double scale = 2.0 / maxExtent;

    std::ostringstream pos, nrm, col;
    pos << '[';
    nrm << '[';
    col << '[';
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (i) { pos << ','; nrm << ','; col << ','; }
        const auto& v = vertices[i];
        appendNumber(pos, (v.position.x - center.x) * scale);
        pos << ','; appendNumber(pos, (v.position.y - center.y) * scale);
        pos << ','; appendNumber(pos, (v.position.z - center.z) * scale);
        appendNumber(nrm, v.normal.x); nrm << ','; appendNumber(nrm, v.normal.y);
        nrm << ','; appendNumber(nrm, v.normal.z);
        appendNumber(col, v.color.x); col << ','; appendNumber(col, v.color.y);
        col << ','; appendNumber(col, v.color.z);
    }
    pos << ']'; nrm << ']'; col << ']';

    std::string previewDataUri;
    Render::Options previewOpts;
    previewOpts.width = std::clamp(previewSize, 16, 4096);
    previewOpts.height = previewOpts.width;
    previewOpts.view = "iso";
    previewOpts.mode = "shaded";
    const Render::Result preview = Render::renderDocument(doc, previewOpts);
    if (preview.ok) {
        const std::string png(preview.png.begin(), preview.png.end());
        previewDataUri = "data:image/png;base64," + base64(png);
    }

    const auto stats = documentStats(doc);
    const int triangleCount = vertices.empty() ? 0 : static_cast<int>(vertices.size() / 3);
    const std::string safeTitle = escapeHtml(title.empty() ? "hypr3d model" : title);
    const std::string fallbackImg = previewDataUri.empty()
        ? std::string()
        : "<img alt=\"Static preview\" src=\"" + previewDataUri + "\">";

    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>)HTML" << safeTitle << R"HTML(</title>
<style>
  :root { color-scheme: dark; }
  * { box-sizing: border-box; }
  html, body { margin: 0; height: 100%; overflow: hidden; background: #10141c; color: #e6edf7;
    font-family: ui-sans-serif, system-ui, -apple-system, "Segoe UI", sans-serif; }
  #stage { position: fixed; inset: 0; }
  canvas { width: 100%; height: 100%; display: block; touch-action: none; cursor: grab; }
  canvas.dragging { cursor: grabbing; }
  #panel { position: fixed; top: 14px; left: 14px; padding: 12px 14px; border-radius: 10px;
    background: rgba(16, 20, 28, .78); border: 1px solid #2a3444; backdrop-filter: blur(8px);
    max-width: min(360px, calc(100vw - 28px)); }
  #panel h1 { margin: 0 0 4px; font-size: 15px; font-weight: 650; overflow-wrap: anywhere; }
  #panel p { margin: 0; color: #98a8be; font-size: 12px; line-height: 1.5; }
  #toolbar { position: fixed; left: 50%; bottom: 16px; transform: translateX(-50%);
    display: flex; gap: 8px; align-items: center; padding: 8px 10px; border-radius: 999px;
    background: rgba(16, 20, 28, .82); border: 1px solid #2a3444; backdrop-filter: blur(8px);
    font-size: 12px; max-width: calc(100vw - 24px); flex-wrap: wrap; justify-content: center; }
  button { border: 1px solid #3a4658; background: #1d2633; color: #e6edf7; padding: 6px 12px;
    border-radius: 999px; font: inherit; cursor: pointer; }
  button:hover { background: #273246; }
  label { display: inline-flex; gap: 5px; align-items: center; color: #c8d4e6; cursor: pointer; }
  #fallback { position: fixed; inset: 0; display: none; flex-direction: column; gap: 14px;
    align-items: center; justify-content: center; padding: 24px; text-align: center; background: #10141c; }
  #fallback img { max-width: min(80vw, 560px); max-height: 68vh; border-radius: 12px; border: 1px solid #2a3444; }
  #fallback p { margin: 0; color: #98a8be; font-size: 13px; }
</style>
</head>
<body>
<div id="stage"><canvas id="gl"></canvas></div>
<div id="fallback">)HTML" << fallbackImg << R"HTML(<p id="fallback-text">WebGL is not available in this browser.</p></div>
<div id="panel">
  <h1>)HTML" << safeTitle << R"HTML(</h1>
  <p>)HTML" << stats["objects"].asNumber() << " objects · " << stats["vertices"].asNumber()
       << " vertices · " << stats["triangles"].asNumber() << R"HTML( triangles</p>
</div>
<div id="toolbar">
  <button id="reset" type="button">Reset view</button>
  <label><input id="spin" type="checkbox"> Auto-rotate</label>
  <span style="color:#72839b">Drag: orbit · Shift/right-drag: pan · Wheel: zoom</span>
</div>
<script>
const GEOM = {
  pos: )HTML" << pos.str() << R"HTML(,
  nrm: )HTML" << nrm.str() << R"HTML(,
  col: )HTML" << col.str() << R"HTML(
};
const TRIANGLES = )HTML" << triangleCount << R"HTML(;
(function () {
  const canvas = document.getElementById('gl');
  const fallback = document.getElementById('fallback');
  const gl = canvas.getContext('webgl', { antialias: true }) || canvas.getContext('experimental-webgl');
  if (!gl) {
    canvas.style.display = 'none';
    fallback.style.display = 'flex';
    return;
  }
  function compile(type, source) {
    const shader = gl.createShader(type);
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
    return shader;
  }
  const program = gl.createProgram();
  gl.attachShader(program, compile(gl.VERTEX_SHADER,
    'attribute vec3 aPos; attribute vec3 aNorm; attribute vec3 aColor;' +
    'uniform mat4 uMVP; varying vec3 vNorm; varying vec3 vColor;' +
    'void main(){ vNorm = aNorm; vColor = aColor; gl_Position = uMVP * vec4(aPos, 1.0); }'));
  gl.attachShader(program, compile(gl.FRAGMENT_SHADER,
    'precision mediump float; varying vec3 vNorm; varying vec3 vColor;' +
    'void main(){ vec3 n = normalize(vNorm); if(!gl_FrontFacing) n = -n;' +
    'vec3 l = normalize(vec3(0.45, -0.65, 0.9)); float d = max(dot(n, l), 0.0);' +
    'vec3 c = vColor * (0.32 + 0.68 * d); c += vec3(0.05);' +
    'gl_FragColor = vec4(c, 1.0); }'));
  gl.linkProgram(program);
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
    canvas.style.display = 'none'; fallback.style.display = 'flex'; return;
  }
  gl.useProgram(program);
  function buffer(data, name) {
    const b = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, b);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(data), gl.STATIC_DRAW);
    const loc = gl.getAttribLocation(program, name);
    gl.enableVertexAttribArray(loc);
    gl.vertexAttribPointer(loc, 3, gl.FLOAT, false, 0, 0);
  }
  buffer(GEOM.pos, 'aPos'); buffer(GEOM.nrm, 'aNorm'); buffer(GEOM.col, 'aColor');
  const uMVP = gl.getUniformLocation(program, 'uMVP');
  gl.enable(gl.DEPTH_TEST);
  gl.clearColor(0.063, 0.078, 0.11, 1);

  let azim = -Math.PI / 4, elev = 0.55, dist = 3.2;
  const target = [0, 0, 0];
  const start = { azim: -Math.PI / 4, elev: 0.55, dist: 3.2, target: [0, 0, 0] };

  function sub(a, b) { return [a[0]-b[0], a[1]-b[1], a[2]-b[2]]; }
  function cross(a, b) { return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]]; }
  function dot(a, b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }
  function norm(a) { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0]/l, a[1]/l, a[2]/l]; }
  function lookAt(eye, center) {
    const z = norm(sub(eye, center));
    const x = norm(cross([0, 0, 1], z));
    const y = cross(z, x);
    return [x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0,
            -dot(x, eye), -dot(y, eye), -dot(z, eye), 1];
  }
  function perspective(fovy, aspect, near, far) {
    const f = 1 / Math.tan(fovy / 2), nf = 1 / (near - far);
    return [f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) * nf, -1,
            0, 0, 2 * far * near * nf, 0];
  }
  function multiply(a, b) {
    const o = new Float32Array(16);
    for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) {
      o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] +
                     a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
    }
    return o;
  }
  function resize() {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = Math.max(1, Math.floor(canvas.clientWidth * dpr));
    const h = Math.max(1, Math.floor(canvas.clientHeight * dpr));
    if (canvas.width !== w || canvas.height !== h) {
      canvas.width = w; canvas.height = h; gl.viewport(0, 0, w, h);
    }
  }
  function draw() {
    resize();
    const ce = Math.cos(elev), se = Math.sin(elev);
    const eye = [target[0] + dist * ce * Math.cos(azim),
                 target[1] + dist * ce * Math.sin(azim),
                 target[2] + dist * se];
    const view = lookAt(eye, target);
    const proj = perspective(38 * Math.PI / 180, canvas.width / canvas.height, 0.05, 80);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.uniformMatrix4fv(uMVP, false, multiply(proj, view));
    gl.drawArrays(gl.TRIANGLES, 0, TRIANGLES * 3);
  }
  let dragging = false, panning = false, lastX = 0, lastY = 0;
  canvas.addEventListener('contextmenu', function (e) { e.preventDefault(); });
  canvas.addEventListener('pointerdown', function (e) {
    dragging = true; panning = e.button === 2 || e.shiftKey;
    lastX = e.clientX; lastY = e.clientY;
    canvas.classList.add('dragging');
    canvas.setPointerCapture(e.pointerId);
  });
  canvas.addEventListener('pointermove', function (e) {
    if (!dragging) return;
    const dx = e.clientX - lastX, dy = e.clientY - lastY;
    lastX = e.clientX; lastY = e.clientY;
    if (panning) {
      const ce = Math.cos(elev), se = Math.sin(elev);
      const forward = [ce * Math.cos(azim), ce * Math.sin(azim), se];
      const right = norm([-Math.sin(azim), Math.cos(azim), 0]);
      const up = cross(right, forward);
      const factor = dist * 0.0018;
      for (let i = 0; i < 3; i++) target[i] += (-right[i] * dx + up[i] * dy) * factor;
    } else {
      azim -= dx * 0.008;
      elev = Math.max(-1.45, Math.min(1.45, elev + dy * 0.008));
    }
  });
  function endDrag() { dragging = false; panning = false; canvas.classList.remove('dragging'); }
  canvas.addEventListener('pointerup', endDrag);
  canvas.addEventListener('pointercancel', endDrag);
  canvas.addEventListener('wheel', function (e) {
    e.preventDefault();
    dist = Math.max(0.8, Math.min(14, dist * Math.exp(e.deltaY * 0.001)));
  }, { passive: false });
  canvas.addEventListener('dblclick', reset);
  function reset() {
    azim = start.azim; elev = start.elev; dist = start.dist;
    for (let i = 0; i < 3; i++) target[i] = start.target[i];
  }
  document.getElementById('reset').addEventListener('click', reset);
  const spin = document.getElementById('spin');
  function frame() {
    if (spin.checked && !dragging) azim += 0.006;
    draw();
    requestAnimationFrame(frame);
  }
  requestAnimationFrame(frame);
})();
</script>
</body>
</html>
)HTML";
    return html.str();
}

}  // namespace hypr3d::Viewer
