# hypr3d — Requirements Baseline

| Field | Value |
|---|---|
| Version | 0.1 (baseline for review) |
| Date | 2026-12-27 |
| Source inputs | Project charter, architecture overview, requirements discussion |
| Related documents | [viability-analysis.md](viability-analysis.md), [../software-specification.html](../software-specification.html) |

## How to read this document

- **Priority (MoSCoW):** **Must** = required for the first usable release (v1); **Should** = expected for v1, may slip with an explicit decision; **Could** = stretch or post-v1 candidate.
- **Verify:** `T` automated test, `B` benchmark, `I` inspection/demo, `E` zero-shot agent evaluation, `R` review/audit.
- **Acceptance** describes the observable condition that closes the requirement. Numbers marked *provisional* are confirmed or revised by the M0 benchmark spike.
- Scope exclusions (Won't for v1) are listed in §12.

## Summary

| Group | Prefix | Must | Should | Could | Total |
|---|---|---:|---:|---:|---:|
| Agent interface | AI | 9 | 1 | 0 | 10 |
| Language | LN | 8 | 2 | 0 | 10 |
| Modeling & scene | MD | 10 | 0 | 1 | 11 |
| Materials & UV | MU | 4 | 1 | 1 | 6 |
| Rendering | RD | 4 | 2 | 1 | 7 |
| Game asset ops | GA | 4 | 1 | 0 | 5 |
| Validation | VL | 3 | 1 | 1 | 5 |
| Interchange (IO) | IO | 4 | 1 | 1 | 6 |
| Non-functional | NF | 10 | 0 | 0 | 10 |
| **Total requirements** | | **56** | **9** | **5** | **70** |
| Constraints (mandatory, not prioritised) | CN | — | — | — | 7 |

## Goal traceability

| Charter goal | Primary requirement groups |
|---|---|
| G1 Confusing-free agent surface | AI, NF-06, NF-09 |
| G2 Expressive, learnable language | LN, NF-09 |
| G3 Game-ready modeling | MD, MU, GA, IO |
| G4 Fast verify loop | RD, VL, NF-01, NF-03 |
| G5 Clean interoperability | IO, GA-05 |
| G6 Compact, portable, headless | NF-02, NF-05, NF-08, NF-10, CN |

---

## 1. Agent interface (AI)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| AI-01 | Must | Expose exactly eight agent tools: `create`, `read`, `update`, `delete`, `run`, `render`, `export`, `spec`. No other tools are exposed to the agent. | `tools/list` returns those 8 names and nothing else. | T |
| AI-02 | Must | Keep the combined tool JSON schemas compact: ≤ 1,500 `o200k` tokens for all 8 definitions. | CI measures serialized `tools/list` with `o200k` tokenizer; budget enforced. | T/B |
| AI-03 | Must | Address all entities by stable string paths/names (objects, materials, collections, images, modifier names). No tool requires numeric vertex/face indices. | Every tool schema and example uses string IDs only; renaming updates references or is refused if referenced. | T/I |
| AI-04 | Must | Mutating tools (`create`, `update`, `delete`, `run`) are atomic: on syntax error, evaluation error, failed `expect`, or internal failure the document is unchanged. | Injected failure tests leave scene snapshot hash identical. | T |
| AI-05 | Must | Tool responses are compact observations: changed entities, key stats (tris, verts, bbox, materials), warnings, and errors; clean success stays small. | Golden response snapshots for representative scene sizes; large scenes summarized, never dumped. | T/I |
| AI-06 | Must | Errors are self-describing: line/column, expected vs found, nearest valid operation/argument ("did you mean"), and the relevant `spec` topic. | Error corpus tests assert message fields for parse, unknown op, wrong arity, type, and assertion failures. | T |
| AI-07 | Must | Every tool is available as a CLI subcommand (`hypr3d <tool> …`) through the same dispatcher and semantics as MCP. | Parity tests run identical request scripts through CLI and MCP and compare normalized results. | T |
| AI-08 | Must | Provide a stateful stdio MCP server (`hypr3d mcp`, JSON-RPC 2.0; `initialize`, `ping`, `tools/list`, `tools/call`) with a persistent document and renderer context. | MCP conformance test drives the server over pipes across multiple calls; state persists between calls. | T |
| AI-09 | Must | Provide progressive documentation: `spec` returns the compact cheat sheet and topic docs (`language`, `selectors`, `modifiers`, `materials`, `uv`, `game`, `render`, `io`, `limits`, `stdlib`); `SKILL.md` alone (≤ ~4k tokens) is sufficient for core zero-shot workflows. | Topic list and content exist; token count of `SKILL.md` checked in CI; agent evaluation uses only `SKILL.md` + tool results. | T/E |
| AI-10 | Should | Confine all file reads/writes to configured project roots (`--root` / environment) and reject path traversal; document behavior when no root is configured. | Traversal and symlink escape tests are refused before any write. | T |

## 2. Language — Hypr-Pipe (LN)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| LN-01 | Must | Parse and evaluate a clean-room superset of Sculta-Pipe syntax: variables, `def` macros, `|` pipe chains, positional and keyword arguments, list literals, comprehensions (`for`/`if`), `if/else` expressions, `range()`, comments. | Language test suite covers each construct and a corpus of Sculta-style scripts (written for this project) runs or reports a documented difference. | T |
| LN-02 | Must | Model in Z-up coordinates with metres as the default unit; support `units("mm" \| "cm" \| "m" \| "in" \| "ft")` and unit conversion on export. | Unit tests for dimensions, placement, and export scaling. | T |
| LN-03 | Must | Persist top-level scalar/entity bindings across calls in a session; names prefixed with `_` are local to the call. Scripts can be saved and re-run. | Session test creates in one call and uses the binding in the next; `_` values do not leak. | T |
| LN-04 | Must | Provide selection algebra over faces, edges, and vertices: predicates (normal direction, material, area, boundary, sharp, connectivity, position), set operators `&`, `|`, `-`, navigation (`grow`, `loop`, `ring`, `similar`), and `save("name")` / `"name"` recall. | Selector tests on box, cylinder, subdivided plane, multi-material mesh, and open mesh with expected counts and memberships. | T |
| LN-05 | Must | Provide destructive mesh edit operations: `extrude`, `inset`, `bevel`, `loopcut`, `bisect`, `bridge`, `spin`, `subdivide`, `weld`, `dissolve`, `separate`, `join`, `flip`, `recalc_normals` (exact set may grow, not shrink). | Script tests verify topology/geometry invariants for each operation. | T |
| LN-06 | Must | Provide non-destructive modifiers with the uniform form `mod("type", args…)` (bevel, mirror, array, radial, solidify, subsurf, boolean, decimate, triangulate), addressable by name for update/remove/reorder/apply. | Script test adds a modifier, updates its parameters, reorders, applies, and removes it; evaluated mesh matches expectation at each step. | T |
| LN-07 | Must | Provide domain builtins: materials (`material`, `mat`), UV (`seams`, `uv_unwrap`, `uv_pack`, `uv_scale`, `texel_density`), scene (`collection`, `link`, `instance`, `pivot`, `socket`, `align`, `on`, `snap`), and game ops (`lod`, `collision`, `triangulate`, `expect`). | Builtin coverage tests for each namespace; unknown name errors suggest the nearest builtin. | T |
| LN-08 | Must | Evaluation is deterministic (same document + script → same geometry, ordering, and diagnostics) and enforces documented limits (statements, faces, list sizes, macro depth, memory, timeout) with clear errors. | Determinism test hashes outputs across runs; limit tests trigger each guard without crashing. | T |
| LN-09 | Should | `expect(condition, "message")` assertions are evaluated as part of the transaction and roll back the call on failure with measured values in the error. | Failing assertion leaves document unchanged and reports actual vs expected. | T |
| LN-10 | Should | `spec(topic: "grammar")` (CLI `hypr3d spec grammar`) emits a GBNF grammar constrained-decoding-compatible with the parser. | Grammar parses a valid corpus with a GBNF validator; parser/grammar sync test. | T |

## 3. Modeling and scene (MD)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| MD-01 | Must | Provide primitives: box, plane, circle/polygon, cylinder, cone, sphere, icosphere, torus; parameters include dimensions, segments, `at`/`z0` placement. | Primitive snapshot tests verify dimensions, bounds, face counts. | T |
| MD-02 | Must | Provide 2D profile and sweep operations: `polyline`/`fillet2d`, `circle2d`, `rect2d`, `extrude2d`, `revolve`, `loft`, `sweep` (with optional plane choice). | Profile → solid tests for a filleted plate, revolved wheel rim, lofted car panel, swept pipe. | T |
| MD-03 | Must | Provide transforms and placement: `move`, `rot`, `scale`, `mirror`, `align` (min/center/max on an axis), `on`, `snap`, `align_z0`. | Transform/placement tests including rotated-parent alignment. | T |
| MD-04 | Must | Provide direct mesh edits listed in LN-05 with selector-based targets; edits never silently corrupt topology. | Operation tests validate half-edge invariants before/after; failure cases roll back. | T |
| MD-05 | Must | Provide non-destructive modifier stack: bevel, mirror, array, radial, solidify, subsurf, boolean, decimate, triangulate; modifiers are ordered, named, toggleable, and editable. | Modifier stack API and evaluation tests; base mesh unchanged after stack edits. | T |
| MD-06 | Must | Provide booleans (`add`, `cut`, `intersect`) robust on closed solids, using a proven library where appropriate; invalid/open operands fail gracefully with a clear error or documented warning and never crash. | Boolean suite (boxes, cylinders, spheres, coplanar faces, multi-tool cuts) plus malformed-input tests; no crash/NaN. | T |
| MD-07 | Must | Support game-style geometry: open surfaces, boundary edges, ngons, disconnected shells, interpenetrating sub-meshes, non-manifold edges; validation reports these as info/warning rather than blocking. | Open mesh, open box, intersecting-parts asset, and non-manifold fixture are created, edited, rendered, exported. | T |
| MD-08 | Must | Provide a scene document: collections, objects, parenting/hierarchy, transforms, visibility, tags, linked instances/duplicates (`instance`), and delete/reparent. | Document tests for nested hierarchy transforms, instance sharing, collection membership, and cleanup. | T |
| MD-09 | Must | Provide pivots/origins and named socket/empty markers; sockets survive export as glTF nodes. | Pivot test rotates around chosen origin; sockets appear as named nodes in exported GLB. | T |
| MD-10 | Must | Provide history/transactions: automatic snapshot per mutating call plus `checkpoint`, `undo`, `redo`, `rollback`, `reset` through `run`. | Undo/redo/rollback tests restore exact document hashes, including after multi-step scripts. | T |
| MD-11 | Could | Provide curve objects with bevel/sweep, simple deformers (bend, twist, taper), and basic `text3d`. Post-v1 unless pulled in. | Each feature has a demo script and test if implemented. | T |

## 4. Materials and UV (MU)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| MU-01 | Must | Provide principled PBR materials: base colour, metallic, roughness, emissive, alpha/transmission (as supported by export), normal/occlusion references; texture images (PNG/JPEG) for albedo, metallic-roughness, normal, emissive, occlusion; named registry. | Material create/update/delete tests; GLB export embeds textures and factors; preview renders show the material. | T/I |
| MU-02 | Must | Support multiple material slots per mesh with per-face assignment (by selector) and unassigned-slot reporting. | Multi-material object exports with multiple primitives and correct assignment; validation flags missing assignments. | T |
| MU-03 | Must | Support flat and smooth shading, computed normals, MikkTSpace tangents when normal maps are present, and optional vertex colours / colour attributes. | Normal/tangent tests; GLB contains NORMAL and TANGENT where required; vertex colours round-trip. | T |
| MU-04 | Must | Provide a UV pipeline: mark seams via selector, unwrap (smart/angle-based and/or LSCM via a proven library), pack islands with margin, transform/scale UVs, and multiple named UV channels (primary required). | Unwrap tests check coverage > 0 and no out-of-range coordinates on standard shapes; pack test checks non-overlap within tolerance. | T |
| MU-05 | Should | Report UV quality: texel density per object, coverage, out-of-range percentage, overlap percentage; `texel_density()` sets/checks target. | Validation and read query return the metrics for fixtures with known defects. | T |
| MU-06 | Could | Procedural material sources (checker, noise, brick), lightmap UV channel, and texture baking (AO, normal from high to low). Post-v1 candidates. | If implemented: deterministic output hashes and preview checks. | T/I |

## 5. Rendering and preview (RD)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| RD-01 | Must | `render` writes PNG previews with selectable view (`quad`, `front`, `back`, `left`, `right`, `top`, `bottom`, `iso`), optional target/selection framing, orthographic and perspective cameras, configurable size (default 512; 1024 common), transparent background, and labeled multi-view sheets. | Fixture renders for each view; image dimensions/alpha verified; framing covers target bounding box. | T |
| RD-02 | Must | Support diagnostic modes: `shaded` (PBR), `clay`, `wire`, `uv` (checker), `normals`, `material_id`, `section` (clipped cutaway). | Each mode renders a fixture PNG differing from the others and matching mode-specific assertions (e.g. checker colours in `uv`). | T/I |
| RD-03 | Must | Abstract rendering behind a backend interface with an always-available built-in CPU rasterizer used for diagnostic modes, fallback shaded output, and deterministic golden tests; builds and runs without Vulkan. | Build with Vulkan disabled; all modes render; golden images byte-stable. | T |
| RD-04 | Must | Provide an optional offscreen Vulkan backend for higher-quality PBR shaded previews, usable with VROOOM (CPU ICD), Lavapipe, or a hardware GPU ICD; backend selection is automatic (`auto`: hardware → VROOOM → rasterizer) and never changes the tool schema. | Backend selected at runtime from environment; if Vulkan/VROOOM unavailable, render still succeeds via fallback; backend name reported in stats. | T/I |
| RD-05 | Should | Persistent renderer context in the MCP server; warm render targets recorded from the M0 benchmark (initial targets: 512 px quad ≤ 300 ms, 1024 px quad ≤ 1.2 s on the reference CPU for a 150k-triangle scene; cold start budget documented). | Benchmark harness measures warm/cold render times and RSS; final targets committed in spec v0.2. | B |
| RD-06 | Should | Studio/outdoor environment lighting presets, ground shadow, basic shadows and ambient occlusion in shaded previews (Vulkan backend; approximated in fallback where practical). | Visual fixtures for presets; previews show material differences and contact shadows. | T/I |
| RD-07 | Could | Turntable frame sequences; ray-query AO/normal baking using Vulkan. Post-v1 candidates with performance caveats. | If implemented: benchmark and golden checks. | B/T |

## 6. Game asset operations (GA)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| GA-01 | Must | Generate named LOD chains from an object with ratios or target triangle counts, preserving UVs/materials; expose LODs in `read` and GLB export. | LOD test creates 2–3 levels with expected monotonic triangle reduction and valid geometry; exported nodes/names documented. | T |
| GA-02 | Must | Generate collision proxies: box, convex hull, and simplified mesh; named accordingly and selectable for export with or without the visual mesh. | Collision tests verify bounds/hull containment and GLB/OBJ export selection. | T |
| GA-03 | Must | Support triangle/vertex-budget checks through `expect(...)` and validation profiles so scripts can enforce budgets at build time. | Failing budget assertion rolls back; profile thresholds are applied in `read(checks: true)`. | T |
| GA-04 | Must | On export, support triangulation (per file or option), correct winding/normal orientation, and predictable n-gon handling; exported meshes pass a glTF validator. | Export fixtures validated by a glTF validator; manual winding fixtures are corrected or reported. | T |
| GA-05 | Should | Export sockets/empties and pivots as named glTF nodes with correct transforms; support scene-level export of LODs and collisions. | Exported node names/transforms asserted in GLB JSON. | T |

## 7. Validation (VL)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| VL-01 | Must | `read(checks: true)` returns a compact game-readiness report (scene or target), with findings: entity, rule, severity, measured vs threshold, hint. Clean scenes produce a minimal/empty finding list. | Fixture scenes with known defects produce the expected rules only; clean fixture produces no findings. | T |
| VL-02 | Must | Implement checks: degenerate/zero-area faces, NaN vertices, non-manifold and boundary edges (warning), flipped winding, unapplied scale/pivot, missing UVs/normals/tangents, UV out-of-range, missing materials/texture references, triangle/vertex budgets, LOD ratios, missing collision, naming, hierarchy cycles, empty objects, grounding. | One fixture per rule with true-positive and true-negative cases. | T |
| VL-03 | Must | Provide profiles `prop`, `vehicle`, `building`, `kit` with default thresholds and severities, overridable per call/document. | Profile tests use the same scene under different profiles to change findings. | T |
| VL-04 | Should | Provide measurements (bbox, dimensions, triangle/vertex counts, volume where closed, surface area, material breakdown) and contact/interference analysis between parts; assertions and lint share the same rule implementations. | Measurement fixtures with known values; contact fixtures classify touching, overlapping, and separated parts. | T |
| VL-05 | Could | Machine-readable JSON output mode for validation and measurements for CI integration. | Schema test for JSON output. | T |

## 8. Interchange / IO (IO)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| IO-01 | Must | Export GLB (primary) and glTF (JSON + external/embedded buffers) with hierarchy, transforms, materials, embedded textures, UVs, normals, vertex colours, shared mesh instances; select scene or selection; options for triangulate, apply modifiers, unit scale, Y-up/Z-up conversion. | Exported files pass Khronos glTF Validator; round-trip re-import preserves structure (within documented tolerances); loads in Godot and one other engine/validator. | T/I |
| IO-02 | Must | Import GLB/glTF into the document as objects with hierarchy, materials, textures, UVs, normals; imported entities behave like created ones. | Round-trip and fixture import tests; unsupported features reported as warnings. | T |
| IO-03 | Must | Export and import OBJ (with materials/UVs), export STL (binary and ASCII), import/export PNG; image import for textures. | Fixture round-trips and third-party loader checks. | T |
| IO-04 | Must | Save and load the native document (`.hypr3d`) and scripts (`.hypr`) so a session can be resumed exactly; format is versioned. | Save/load produces identical document hash and working session; version mismatch error is clear. | T |
| IO-05 | Should | Exports are atomic (write temp then rename), create missing parent directories, support multiple outputs in one call, and honor project-root confinement. | Failure injection leaves no partial target; multi-output test writes all files. | T |
| IO-06 | Could | FBX export/import, USD/USDZ, `.blend` via optional local Blender bridge, 3MF/DXF/SVG/STEP. Post-v1 candidates. | Each format added with fixture tests and format validation. | T |

## 9. Non-functional requirements (NF)

| ID | Pri | Requirement | Acceptance criteria | Verify |
|---|---|---|---|---|
| NF-01 | Must | Performance: interactive editing. Provisional targets on the reference Linux x86-64 machine: typical modeling op median ≤ 50 ms; 10k-statement script ≤ 1 s; GLB export of a 100k-triangle scene ≤ 1 s; warm 512 px quad preview ≤ 300 ms; MCP call overhead (excluding work) ≤ 10 ms. Final numbers fixed after the M0 benchmark. | Benchmark suite in CI (tracked over time) reports each metric against target; regressions flagged. | B |
| NF-02 | Must | Memory: a typical mid-size scene (≤ 500k triangles, 256 MB textures) stays under 512 MB RSS; allocation guards return a clean error instead of crashing or exhausting the machine. | Memory benchmark; limit tests assert clean error at configured caps. | B/T |
| NF-03 | Must | Determinism: identical document + script produces identical geometry, ordering, IDs, validation output, and export bytes (render output: byte-identical for the fallback rasterizer, visually stable/tolerance-checked for Vulkan). | Repeat-run hash tests in CI across processes and thread counts; randomized hash-map iteration is prohibited in ordered outputs. | T |
| NF-04 | Must | Reliability: malformed scripts, malformed mesh files, runaway loops, and internal errors never crash the process; errors are reported and state rolls back. Fuzz corpus + sanitizers must be clean. | CI runs ASan/UBSan suites and parser/mesh fuzz corpus; zero crashes over the corpus. | T |
| NF-05 | Must | Portability: Linux x86-64 is the primary platform; Linux ARM64 should build and run; Windows and macOS must at least build and run with the CPU rasterizer backend (no VROOOM dependency); platform-specific code is isolated. | CI build matrix (Linux x86-64 mandatory; others best-effort/nightly) compiles and runs core tests. | T |
| NF-06 | Must | Security: scripts run in a sandboxed language runtime with no arbitrary host execution; file access only through allowed IO builtins and confined roots; enforce statement, loop, memory, macro-depth, and time limits; validate all MCP inputs by schema before execution. | Abuse tests: path traversal, huge allocations, deeply nested expressions, oversized requests, unknown args — all rejected cleanly. | T |
| NF-07 | Must | Maintainability: modular libraries with clear ownership, public headers documented, no compiler warnings under the project's warning set, unit + script snapshot + golden-image + integration tests, CI running build, tests, and sanitizer job. | `ctest` green in CI; warning-clean build; module dependency rules checked. | T/R |
| NF-08 | Must | Build experience: CMake ≥ 3.20 with presets, dependencies fetched or vendored via FetchContent/vendor directory and pinned, debug and release builds, tests optional, Vulkan backend optional (`HYPR3D_ENABLE_VULKAN`), no Rust toolchain needed for a default build; clean build on the reference machine under 5 minutes (excluding dependency download). | Fresh clone → configure → build → ctest documented and verified in CI. | T/B |
| NF-09 | Must | Agent learnability: `SKILL.md` ≤ ~4k tokens; zero-shot agent evaluation (given only `SKILL.md` and the 8 tools) reaches ≥ 80% pass@1 on the baseline task set (building module, car study, prop, repair/validation task) and median ≤ 8 tool calls per task; results published in the repo. | Evaluation harness runs against at least two models; results recorded; failures feed `SKILL.md`/error-message improvements. | E/B |
| NF-10 | Must | Licensing: permissive project license recommended (MIT or Apache-2.0), clean-room implementation with respect to Sculta (GPL-3.0) and other GPL tools; third-party licenses tracked in a NOTICE/licence inventory; no copied docs, code, or assets. | License audit checklist in repo; dependency inventory review. | R |

## 10. Constraints (CN)

| ID | Constraint | Consequence / verification |
|---|---|---|
| CN-01 | Implementation language is C++20 with CMake; the existing C++17 scaffold is upgraded. | CMake `CXX_STANDARD 20`, `-Wall -Wextra -Wpedantic`; CI uses GCC and Clang. |
| CN-02 | The agent tool surface is hard-capped at 8 tools. | Any new capability must fit an existing tool's arguments/description or the language; CI checks `tools/list` length. |
| CN-03 | Headless and CPU-first: no GPU is required to build, evaluate, render, or export. | Vulkan is optional; CI runs a Vulkan-disabled build and full test suite. |
| CN-04 | VROOOM is experimental (v0.5, Linux/Android, not Khronos-conformant at baseline) and Apache-2.0; it is optional, pinned to a known version, and never required. | Feature flag and automatic fallback; spike records results in docs. |
| CN-05 | Clean-room with respect to Sculta (GPL-3.0): reuse public ideas/compatibility, never code, documentation text, or assets. | Provenance review; no Sculta source/docs copied into the repo. |
| CN-06 | One executable `hypr3d` with CLI subcommands plus `hypr3d mcp`; no separate required server binary. | Packaging test installs a single binary and runs CLI and MCP. |
| CN-07 | Documentation is offline and in-repo; the specification deck is a self-contained HTML file with no external network dependencies. | Open deck with network disabled; no external URLs for fonts/scripts/styles. |

## 11. Assumptions

- Reference machine: Linux x86-64, modern 8-core CPU, 16 GB RAM, no GPU required.
- Dependencies chosen during M0 are permissively licensed and actively maintained.
- The project owner resolves the open decisions in [viability-analysis.md §6](viability-analysis.md#6-open-decisions) before M1 planning is frozen.
- Game-engine validation targets Godot and at least one of Unity/Unreal/glTF-validator; exact engines confirmed in M0.

## 12. Out of scope for v1 (Won't)

Sculpting and dynamic topology, rigging/armatures/skinning, animation, physics/simulation/cloth, texture painting, procedural node-graph shading editor, photoreal path tracing/Cycles-class rendering, full-featured desktop GUI/viewport, native `.blend` file support, mandatory FBX support, and texture baking (AO/normal). These may return as `Could`/post-v1 items after v1 ships.
