# Architecture Overview (Baseline)

Status: proposed baseline v0.1 · 2026-12-27. Nothing below is implemented yet beyond the C++ CMake scaffold; this document fixes the vocabulary and boundaries for the requirements and the specification deck.

## 1. System context

```
                 +----------------------+
   AI agent ---->|  MCP server (stdio)  |--+
                 +----------------------+  |
                                           v
   developer ---> CLI (`hypr3d <tool>`) --> +--> Agent dispatcher (8 tools)
                                                    |
                                                    v
                                    +--------------------------------+
                                    | Document + transaction manager  |
                                    |  snapshot / commit / rollback   |
                                    +---------------+----------------+
                                                    |
                   +----------------+---------------+-----------------+
                   v                v                                 v
             Hypr-Pipe         Validation                       Export / import
          (lex,parse,eval,    (game-readiness lint,             (GLB/OBJ/STL/PNG,
           selectors, ops)     profiles, budgets)                .hypr3d)
                   |
                   v
             Mesh kernel + scene document (half-edge, modifiers, materials, UVs)
                   |
                   v
             Render backends: Vulkan offscreen (VROOOM/Lavapipe/GPU) · CPU rasterizer fallback
```

CLI subcommands and MCP tools are 1:1 over the same dispatcher: `create`, `read`, `update`, `delete`, `run`, `render`, `export`, `spec`.

## 2. The 8 agent tools

| # | Tool | Kind | Purpose |
|---|---|---|---|
| 1 | `create` | C | Create an entity: object from a Hypr expression, collection, material, image, or import an external file (`source`). Returns stable ID and compact observation. |
| 2 | `read` | R | Read-only: outliner/scene summary, one entity's compiled data, measurement queries, validation report (`checks: true`). |
| 3 | `update` | U | Mutate an existing entity: property patch (transform, material, parent, modifiers, visibility) or a Hypr pipe program bound to the target. |
| 4 | `delete` | D | Delete entities with reference checks (objects, collections, materials, modifiers, images). |
| 5 | `run` | Batch | Execute a Hypr program transactionally (macros, loops, comprehensions, multi-object builds). Also hosts `checkpoint` / `undo` / `redo` / `rollback` / `reset`. |
| 6 | `render` | Preview | Deterministic preview PNGs: views, diagnostic modes, target/selection framing, size, transparent background. |
| 7 | `export` | Output | Write deliverables in one call: `.glb`/`.gltf`, `.obj`, `.stl`, `.png`, `.hypr`, `.hypr3d`; scene or selection; options such as triangulate/apply-modifiers. |
| 8 | `spec` | Docs | On-demand specification topics (`language`, `selectors`, `modifiers`, `uv`, `materials`, `game`, `io`, `render`, `limits`, `stdlib`), cheat sheet, GBNF grammar. |

Interface rules: stable string IDs (e.g. `car/body`, `material:paint`, `car/body.bevel`), atomic mutations with rollback, compact observations, self-describing errors, no positional indices required by any tool.

### Call lifecycle

```
request -> schema check -> snapshot -> parse/compile to DocOp IR -> apply to working doc
        -> validation/assertions -> commit + observation   (or rollback + error)
```

Read-only tools (`read`, `render`, `spec`) never mutate the document. `render` and `export` operate on the committed document.

## 3. Hypr-Pipe language (baseline)

A superset of Sculta-Pipe, evaluated by `hypr3d-lang`:

- **Inherited core:** variables, `def` macros, `|` pipe chains, keyword args, list literals, comprehensions with `for`/`if`, `if/else` expressions, `range()`, comments.
- **Coordinates/units:** Z-up, metres by default, `units("mm" | "cm" | "m" | "in" | "ft")`.
- **Selection algebra:** `faces(...)`, `edges(...)`, `verts(...)` predicates (normal direction, material, area, boundary, sharp, connectivity, position), set operators `& | -`, navigation `grow`, `loop`, `ring`, `similar`, and `save("name")` / `"name"` recall.
- **Destructive edit ops:** `extrude`, `inset`, `bevel`, `loopcut`, `bisect`, `bridge`, `spin`, `subdivide`, `weld`, `dissolve`, `separate`, `join`, `flip`, `recalc_normals`.
- **Non-destructive modifiers:** `mod("bevel", ...)`, `mod("mirror", ...)`, `mod("array", ...)`, `mod("radial", ...)`, `mod("solidify", ...)`, `mod("subsurf", ...)`, `mod("boolean", ...)`, `mod("decimate", ...)`, `mod("triangulate")`; add/update/remove/apply/reorder by name; export can apply the stack or keep nodes.
- **Document/scene:** `material(...)`, `mat(...)`, `collection`, `link`, `instance`, `pivot`, `socket`, `align`/`on`/`snap`.
- **UV:** `seams`, `uv_unwrap`, `uv_pack`, `uv_scale`, `texel_density`.
- **Game ops:** `lod`, `collision`, `triangulate`, `expect(cond, "msg")`.
- **Diagnostics:** line/column, expected vs found, "did you mean" suggestions naming the relevant `spec` topic; deterministic evaluation with enforced limits (statements, faces, list sizes, macro depth, memory).

`SKILL.md` is the compact entry point (~2–4k tokens): workflow, syntax card, verified recipes, pitfalls, and pointers to `spec(topic)`.

## 4. Document and mesh model

- **Document** — the session root: collections, objects, materials, images, settings, unit. Serialized as `.hypr3d`; scripts as `.hypr`.
- **Entity paths** — `"object:car/body"`, `"material:paint"`, `"collection:car"`, `"image:brick_albedo"`, `"car/body.bevel"`. Names are unique within their parent; auto-suffix on collision.
- **Object** — transform, parent, collection membership, tags, visibility, mesh data reference or linked instance reference, modifier stack, socket markers.
- **Mesh data** — half-edge/polygon mesh with per-face and per-corner attributes: positions, UVs, normals, vertex colors, material slot index, sharp/smooth flags. Supports ngons, open boundaries, disconnected components; non-manifold edges are permitted for game geometry and reported by validation.
- **Modifier stack** — ordered named modifiers evaluated into an evaluated mesh; the base mesh stays editable.
- **Linked instances** — multiple objects referencing one mesh data block; exported as nodes sharing the mesh in GLB.
- **Materials** — principled PBR parameters (base color, metallic, roughness, emissive, alpha, normal, occlusion) and image texture references.
- **Transactions** — copy-on-write snapshots of the document (or per-entity snapshots for large scenes) for checkpoint/undo/redo/rollback/reset.

## 5. Target source layout

```
include/hypr3d/
  core/        # math, mesh, attributes, scene document, modifiers, snapshots
  lang/        # lexer, parser, AST, evaluator, selectors, DocOp IR, diagnostics, limits
  render/      # backend interface, CPU rasterizer, Vulkan offscreen backend
  io/          # glTF/GLB, OBJ, STL, image load/save, native .hypr3d
  validate/    # lint rules, profiles (prop/vehicle/building/kit), measurements
  agent/       # 8-tool dispatcher, JSON schemas, observation formatting
  cli/         # argument parsing, subcommands, MCP stdio server
src/           # matching .cpp files, one static library per module group
shaders/       # GLSL sources compiled to SPIR-V (pbr, wire, uv_checker, normals, clay, id, section)
tests/         # unit, script snapshots, golden renders, agent evals, sample assets
skills/hypr3d/SKILL.md
docs/          # this documentation set
```

CMake targets: `hypr3d_core`, `hypr3d_lang`, `hypr3d_render`, `hypr3d_io`, `hypr3d_validate`, `hypr3d_agent`, and one executable `hypr3d` (bin `hypr3d`) exposing CLI subcommands plus `hypr3d mcp`.

## 6. Rendering strategy

| Backend | Role | Notes |
|---|---|---|
| **Vulkan offscreen** (primary PBR preview when available) | `shaded` PBR previews with textures, MSAA, lighting presets | Uses standard Vulkan C API; no WSI/windowing. ICD selection: hardware GPU if present, else VROOOM, else Lavapipe. VROOOM is experimental (v0.5, Linux/Android, not CTS-conformant) so it is optional, pinned, and feature-flagged. |
| **Built-in CPU rasterizer** (always available) | `clay`, `wire`, `uv`, `normals`, `material_id`, `section`, and fallback for `shaded`; byte-stable golden tests | No GPU or Vulkan dependency; fast, deterministic, small. |

Backend selection is internal (`auto`): the `render` tool schema does not change. The MCP server keeps a persistent device/context so only the first render pays startup cost. Render modes always work on the fallback rasterizer; `shaded` upgrades automatically to Vulkan when available. Shaders are GLSL compiled offline to SPIR-V.

VROOOM specifics (as of 2026-12-27): Google, Apache-2.0, Rust software Vulkan 1.4 ICD, Cranelift JIT + SIMD, multicore tile scheduler, headless surface support, Linux/Android 64-bit only. It is a driver (ICD), not a renderer library; hypr3d loads it through the Vulkan loader by pointing `VK_DRIVER_FILES`/`VK_ICD_FILENAMES` at it.

## 7. Validation model

Validation is a read-only analysis over the evaluated scene, exposed via `read(checks: true)` and shared with script `expect(...)` assertions. Profiles (`prop`, `vehicle`, `building`, `kit`) set thresholds and severities:

- Geometry: degenerate/zero-area faces, NaN vertices, non-manifold and boundary edges (warning by default), flipped winding, ngons (info).
- Shading: missing normals, missing UVs, missing tangents when normal maps exist.
- UV: out-of-range, overlap percentage, coverage, texel density.
- Materials: unassigned slots, missing texture references.
- Game: triangle/vertex budgets per object, LOD ratio sanity, missing collision proxies.
- Scene: transform scale/pivot, naming, hierarchy cycles, empty objects, grounding.

A clean report is short (ideally near-zero tokens); findings include entity, rule, severity, measured value vs threshold, and a hint.

## 8. Export/import

- **Export:** GLB (primary) / glTF with hierarchy, transforms, materials, embedded textures, UVs, normals, vertex colors, shared mesh instances; OBJ, STL (binary/ASCII), PNG; native `.hypr3d`; `.hypr` script. Options: scene vs selection, triangulate, apply modifiers, axis/unit conversion. Atomic write (temp file then rename).
- **Import:** GLB/glTF (objects, hierarchy, materials, textures), OBJ, STL, images (PNG/JPEG) via `create(source=...)` or language `load()`.
- **Post-v1 (`Could`):** FBX, USD, `.blend` via optional Blender bridge, 3MF/DXF/SVG/STEP.

## 9. Baseline status and caveats

- This architecture is a **baseline proposal**, not an implemented system.
- The VROOOM/Vulkan performance and stability assumptions require an M0 spike before the default backend is fixed.
- Performance numbers in the requirements are provisional targets to be confirmed by benchmark.
- The language specification will be written and frozen (v0.1) before kernel implementation begins, so tests and `SKILL.md` can be written against it.
