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
| `render` | Render RGBA PNGs: views `quad`, `front`, `back`, `left`, `right`, `top`, `bottom`, `iso`; modes `shaded`, `clay`, `wire`, `uv`, `normals`, `material_id`, `section`; size 16..4096; optional perspective, transparency, target framing, and section clipping. |
| `export` | Export native `.hypr3d`, glTF 2.0 `glb`/`gltf`, `obj`, `stl`, `stl_ascii`, with optional target, triangulation, and unit conversion. |
| `spec` | Read language, selectors, modifiers, materials, UV, game, render, IO, limits, stdlib, grammar, and skill topics. |

## Workflow

1. **Create/run**: use `create` to add primitives/materials or import native/OBJ files, or `run` a Hypr-Pipe script (from `script` or `file`).
2. **Edit** with Hypr-Pipe: primitives (`box`, `sphere`, `cylinder`, `cone`, `torus`, `plane`, `circle`, `polygon`, `icosphere`), transforms (`move`, `rotate`, `scale`, `mirror`, `align`, `on`, `snap`), selections, mesh edits (`extrude`, `inset`, `bevel`, `subdivide`, `triangulate`, `join`, `separate`, `flip`, `recalc_normals`), modifiers, materials, UV tools, and game helpers (`lod`, `collision`, `expect`). Scripts fail atomically.
3. **Validate** with `read` and `checks:true` (CLI: `hypr3d check <input>`). Findings include missing material/UV, boundary/non-manifold, degenerate faces, flipped winding, ungrounded objects, triangle/vertex budgets, and profile thresholds. Fix errors before export.
4. **Render/view**: render PNGs for visual checks, or run `hypr3d view <input> -o model.html` to produce a self-contained interactive WebGL viewer.
5. **Export** with `export` or `hypr3d export <input> <out> [--format ...]`. Traversal and writes outside `--root` are rejected.

Useful rules: name objects, assign materials and UVs, place geometry with minimum Z on the ground (`z=0`), and validate before export. Tool calls return `{ok:true,result:...}` or `{ok:false,error:{code,message,...}}`; errors include line/column and suggestions when available. Use `hypr3d spec <topic>` or the `spec` tool for exact syntax and limits.
