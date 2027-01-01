---
name: hypr3d
description: Create, edit, validate, render, view, and export mid-size game assets in headless hypr3d using its eight tools, its human CLI, and the Hypr-Pipe language.
---

# hypr3d asset workflow

Use hypr3d through its human CLI (`hypr3d [--root DIR] run|render|view|export|inspect|check|spec`), its agent CLI (`hypr3d [--root DIR] tools|mcp|<tool> <json-args>`), or the MCP server (`hypr3d [--root DIR] mcp`). All session paths are confined to `--root`. The eight agent tools are:

| Tool | Purpose |
|---|---|
| `create` | Create a primitive, material, collision, or LOD, or import a source file. |
| `read` | List objects/materials, inspect a target, get stats, and run validation with `checks:true`. |
| `update` | Apply Hypr-Pipe edits, mutate names/tags/properties, manage materials/collections/modifiers, undo/redo, checkpoints. |
| `delete` | Delete objects or clear session state. |
| `run` | Run Hypr-Pipe scripts atomically (or history commands `undo`, `redo`, `checkpoint`, `rollback`, `reset`). |
| `render` | Render zlib-compressed RGBA PNGs: views `quad`, `front`, `back`, `left`, `right`, `top`, `bottom`, `iso`; modes `shaded`, `clay`, `wire`, `uv`, `normals`, `material_id`, `section`; size 16..4096; `background: "studio"` (`--bg studio`) for bright neutral studio lighting with a soft ground contact shadow; `smooth: false` (`--no-smooth`) for flat normal shading; optional perspective, transparency, target framing, and section clipping. |
| `export` | Export native `.hypr3d`, glTF 2.0 `glb`/`gltf`, `obj`, `stl`, `stl_ascii`, with optional target, triangulation, unit conversion, `y_up` (default true for glTF/GLB; false/`--z-up` keeps Z-up), and `instance` (default true; identical translated copies share a mesh; false/`--no-instance` emits separate meshes). Native export preserves stored per-face smoothing. |
| `spec` | Read language, selectors, modifiers, materials, UV, game, render, IO, limits, stdlib, grammar, and skill topics. |

## Workflow

1. **Create/run**: use `create` to add primitives/materials or import native/OBJ files, or `run` a Hypr-Pipe script (from `script` or `file`).
2. **Edit** with Hypr-Pipe: primitives (`box`, `sphere`, `cylinder`, `cone` with `top_radius`, `torus`, `plane`, `circle`, `polygon`, `icosphere`, `loft`, `revolve`, `sweep`), transforms (`move`, `rotate`, `scale`, `mirror`, `align`, `on`, `snap`), instancing (`inst("copy", "prototype", position=[x, y, z])`), selections, mesh edits (`extrude`, `inset`, `bevel`, `subdivide`, `triangulate`, `join`, `separate`, `flip`, `recalc_normals`), shading (`smooth("obj")`, `flat("obj")`, `auto_smooth("obj", angle=...)`), modifiers, materials, UV tools (`unwrap("obj", pack=true, padding=0.05)` auto-fits UVs to 0..1), scene metadata (`profile("kit")`, `intent("obj", "seated")`, and `cad(watertight=true, strict=true)` for closed-solid CAD mode where open/non-manifold edges are errors and UV/material/grounding requirements are relaxed), and game helpers (`lod`, `collision`, `expect`). Scripts support multi-line indented `def` blocks, `for ... in ...:` loops, math builtins, string `str`/`format`/indexing, and numeric `%` modulo; scripts fail atomically.
3. **Validate** with `read` and `checks:true` (CLI: `hypr3d check <input>`). Findings include missing material/UV, boundary/non-manifold, degenerate faces, flipped winding, ungrounded objects, triangle/vertex budgets, and profile thresholds. In `cad` mode, boundary/non-manifold edges are errors, UV/material/grounding checks are relaxed, and export is blocked until CAD errors are fixed. Fix errors before export.
4. **Render/view**: render PNGs for visual checks (`--bg studio` for bright studio lighting with a ground contact shadow, `--no-smooth` to override stored per-face smoothing with flat shading), or run `hypr3d view <input> -o model.html` to produce a self-contained interactive WebGL viewer with smooth normals by default. The viewer triangulates faces, draws/reports the matching triangle count, and supports drag-orbit, shift/right-drag pan, wheel zoom, double-click or **Reset view**, and **Auto-rotate**; it falls back to a static render if WebGL is unavailable.
5. **Export** with `export` or `hypr3d export <input> <out> [--format ...]`. glTF/GLB defaults to Y-up with shared mesh instances for identical translated copies; use `--z-up` to keep Z-up or `--no-instance` to disable sharing. Native `.hypr3d` export keeps stored per-face smoothing. Traversal and writes outside `--root` are rejected.

Useful rules: name objects, assign materials and UVs, place geometry with minimum Z on the ground (`z=0`), and validate before export. Tool calls return `{ok:true,result:...}` or `{ok:false,error:{code,message,...}}`; errors include line/column and suggestions when available. Use `hypr3d spec <topic>` or the `spec` tool for exact syntax and limits.

Example script and commands:

```hypr
def place_block(i):
    box("blk" + str(i), 1, 1, 1)
    move("blk" + str(i), i * 1.5, 0, 0.5)

for i in range(3):
    place_block(i)

profile("kit")
intent("blk0", "seated")
box("proto", 1, 1, 2)
move("proto", 0, 3, 1)
inst("copy", "proto", position=[2, 0, 0])

cone("frustum", 2, 4, 24, top_radius=1)
loft("lofted", circles=[1, 1.5, 0.5], z=[0, 2, 4], sides=12)
revolve("lathe", profile=[[0.5, 0], [1, 0], [1, 1], [0.5, 1]], segments=12)
sweep("pipe", path=[[0, 0, 0], [0, 0, 2], [1, 0, 4]], radius=0.25, sides=8)

x = [10, 20, 30][-1] % 7
label = format("x=%d s=%s", x, str("ok"))
expect(label == "x=2 s=ok")

smooth("blk0")
auto_smooth("frustum", angle=30)
flat("blk0")
unwrap("blk0", pack=true, padding=0.05)
```

```bash
hypr3d run scene.hypr -o scene.hypr3d
hypr3d render scene.hypr3d -o studio.png --view iso --bg studio --size 768
hypr3d render scene.hypr3d -o flat.png --view iso --no-smooth
hypr3d view scene.hypr3d -o scene.html --title "Hypr3D scene"
hypr3d export scene.hypr3d scene.glb                  # Y-up, shared translated meshes
hypr3d export scene.hypr3d scene-zup.glb --z-up
hypr3d export scene.hypr3d scene-single.glb --no-instance
hypr3d export scene.hypr3d scene-native.hypr3d
```
