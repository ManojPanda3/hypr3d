# hypr3d — Requirement & Specification Viability Analysis

| Field | Value |
|---|---|
| Version | 0.1 (baseline for review) |
| Date | 2026-12-27 |
| Inputs | [requirements.md](requirements.md), [../baseline/project-charter.md](../baseline/project-charter.md), [../baseline/architecture-overview.md](../baseline/architecture-overview.md) |
| Purpose | Judge whether each requirement is achievable as specified, expose risk, and list the spikes/decisions needed before implementation is committed |

## 1. Method and verdicts

Each requirement is assessed on four questions: **technical feasibility** (can we build it with the chosen stack and proven libraries?), **specification clarity** (is it testable as written?), **dependency/maturity risk** (third-party or experimental pieces), and **scope cost** relative to the first usable release.

| Verdict | Meaning |
|---|---|
| **Viable** | Achievable with known techniques/libraries; specification is testable as written; no blocking unknowns |
| **Conditional** | Achievable, but with a stated condition, narrowed scope, quality bar, or risk mitigation that must be tracked |
| **Spike** | Blocked on a time-boxed investigation/benchmark before the specification, target, or default can be fixed |
| **Deferred** | Intentionally not required for v1; requirement stays `Could`/post-v1 |

> A verdict judges the *requirement*, not the current code. Nothing in the product is implemented yet; the existing repository is a C++ CMake scaffold.

## 2. Summary

| Group | Viable | Conditional | Spike | Deferred | Total | Assessment |
|---|---:|---:|---:|---:|---:|---|
| AI — Agent interface | 8 | 2 | 0 | 0 | 10 | **High.** Contract is simple and testable; token budget and learnability need measurement. |
| LN — Language | 7 | 2 | 1 | 0 | 10 | **High/Medium.** Parser and evaluator are straightforward; topology-sensitive selection and advanced edit ops are the main engineering risk. |
| MD — Modeling & scene | 6 | 4 | 0 | 1 | 11 | **Medium.** Scene document and modifiers are well understood; robust mesh editing, booleans, sweep/loft, and snapshot cost need care. |
| MU — Materials & UV | 3 | 2 | 0 | 1 | 6 | **Medium.** PBR/material model is clear; unwrap quality depends on library integration; UV overlap metrics are costly. |
| RD — Rendering | 3 | 1 | 2 | 1 | 7 | **Medium.** Rasterizer is predictable; VROOOM/Vulkan backend and performance targets require a spike. |
| GA — Game ops | 4 | 1 | 0 | 0 | 5 | **High.** LOD decimation quality is the only conditional item. |
| VL — Validation | 3 | 1 | 0 | 1 | 5 | **High.** Rules are deterministic; contact/interference analysis is the costly `Should`. |
| IO — Interchange | 5 | 0 | 0 | 1 | 6 | **High.** glTF/OBJ/STL with mature permissive libraries; exotic formats deferred. |
| NF — Non-functional | 6 | 2 | 2 | 0 | 10 | **Medium/High.** Most are process/architecture choices; performance and learnability targets need benchmarks/evals. |
| **Total** | **45** | **15** | **5** | **5** | **70** | **Overall: viable with scope discipline** — 86% of requirements are viable or conditional; nothing in the `Must` set is fundamentally infeasible. |

Constraint viability (CN-01…CN-07): all seven are accepted and enforceable; CN-04 (VROOOM optional) and CN-05 (clean-room) are the two most important guardrails.

## 3. Requirement viability register

### 3.1 Agent interface

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| AI-01 | Viable | 8-tool surface is a design decision; `tools/list` count is a simple CI assertion. |
| AI-02 | Viable | Token budget is measurable in CI. Risk: `spec`/docs leaking into tool descriptions; keep descriptions terse and topics lazy-loaded. |
| AI-03 | Conditional | Stable names are easy to design; the hard part is deterministic rename/reparent semantics and reference handling. Condition: define rename rules (auto-update references, refuse ambiguous) and test cycles. |
| AI-04 | Viable | Snapshot/rollback architecture makes atomicity structural; test with injected failures. |
| AI-05 | Viable | Observation formatter with summary thresholds; golden snapshots keep it compact. |
| AI-06 | Viable | Central diagnostics module with suggestion index shared by parser/evaluator/builtins. |
| AI-07 | Viable | Single dispatcher, two transports; parity tests are mechanical. |
| AI-08 | Viable | Standard JSON-RPC 2.0 stdio loop; no exotic requirements. Newline-delimited framing and schema validation are well understood. |
| AI-09 | Conditional | Mechanics are viable; the ≤4k token and zero-shot targets must be proven by the evaluation harness (see NF-09). Condition: iterate `SKILL.md` against real agent runs. |
| AI-10 | Viable | Canonical-path + root-containment checks before file operations; standard. |

### 3.2 Language

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| LN-01 | Viable | Recursive-descent parser + tree-walking/bytecode evaluator. Clean-room implementation from the public grammar concepts. Condition: document intentional differences from Sculta explicitly. |
| LN-02 | Viable | Unit enum + conversion factors on document/export; standard. |
| LN-03 | Viable | Session environment table with call-local scope for `_` names; straightforward. |
| LN-04 | Conditional | Predicate selectors and set ops are tractable on a half-edge mesh; ambiguity on non-manifold/boundary geometry is the risk. Condition: define selector semantics on boundaries/non-manifold cases with fixture tests before kernel work. |
| LN-05 | Conditional | Simple ops (extrude, inset, bevel on clean topology, subdivide, flip, join) are feasible; loopcut, bridge-loop, bisect with ngons, and bevel on complex junctions are the hardest mesh-kernel work. Condition: phase the op list, establish half-edge invariants + fuzz tests first. |
| LN-06 | Viable | Modifier interface + evaluated-mesh cache is standard; each modifier is independent and testable. |
| LN-07 | Viable | Mostly dispatch to core/material/UV/scene/validation modules; large surface but low uncertainty per builtin. |
| LN-08 | Viable | Determinism via ordered containers and stable IDs; limits are explicit counters checked in evaluator loops and allocators. |
| LN-09 | Viable | Assertions compile to checks evaluated pre-commit; rollback is already the transaction model. |
| LN-10 | Spike | Keeping a hand-written GBNF in sync with the parser is maintenance risk. Spike: generate grammar from one AST/schema source or add parser-vs-grammar sync tests. Low priority (`Should`). |

### 3.3 Modeling and scene

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| MD-01 | Viable | Primitive tessellation is well-defined and testable. |
| MD-02 | Conditional | Extrude/revolve are easy; loft/sweep on arbitrary curves can self-intersect and need a robust parametrization and skip/cap policy. Condition: start with polyline/2D profiles + known-good loft rails, document failure modes. |
| MD-03 | Viable | Transform math with parent matrices; test against hand-computed cases. |
| MD-04 | Conditional | Same kernel risk as LN-05; selectors and edits need invariant checks and rollback on degenerate output. |
| MD-05 | Viable | Modifier stack is an ordered list of parameter records + evaluation; no blocking unknowns. |
| MD-06 | Conditional | General mesh booleans are notoriously hard; mitigation: use a proven library (`manifold`, Apache-2.0) for closed solids, restrict guarantees to manifold operands, and define graceful failure/warning for open or degenerate operands. Spike: verify library integration and coplanar/ngon behavior. |
| MD-07 | Viable | Half-edge structure with explicit boundary/non-manifold handling; validation policy is configurable. Key discipline: every op/export path must tolerate them. |
| MD-08 | Viable | Document tree with collections + parent links + shared mesh refs; standard, testable. |
| MD-09 | Viable | Pivots as object/transform origin metadata; sockets as empty objects exported as nodes. |
| MD-10 | Conditional | Correctness is easy; copy-on-write snapshot cost for large meshes may hurt. Mitigation: persistent/shared mesh buffers with structural sharing or per-entity dirty snapshots; benchmark in NF-01. |
| MD-11 | Deferred | Curves/deformers/text are useful but not required for the first usable release; defer to keep M1/M2 focused. |

### 3.4 Materials and UV

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| MU-01 | Viable | Principled parameter set maps cleanly to glTF metallic-roughness; texture loading via stb_image; testable. |
| MU-02 | Viable | Per-face material indices + primitive splitting on export; standard. |
| MU-03 | Viable | Normal computation and MikkTSpace tangents are established algorithms. |
| MU-04 | Conditional | Integrating a proven unwrapper (`xatlas`, MIT) is feasible; quality on hard-surface/auto-seamed meshes varies and seam marking UX matters. Condition: validate against a fixture set (box, cylinder, car panel, wall) for coverage and distortion bounds. |
| MU-05 | Conditional | Texel density and out-of-range are cheap; true UV **overlap percentage** requires rasterizing UV triangles into a grid, which is O(area) and approximate. Condition: define resolution/tolerance and keep it a `Should`. |
| MU-06 | Deferred | Procedural textures, lightmap UVs, and baking add large scope (maps, samplers, high-to-low projection) with no blocking need for v1. |

### 3.5 Rendering

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| RD-01 | Viable | Orthographic/perspective camera framing from bbox, offscreen fixed-size targets, PNG writer; straightforward. |
| RD-02 | Viable | Modes map to shader variants on Vulkan and lightweight passes in the rasterizer; each is visually verifiable. |
| RD-03 | Viable | A compact tile/scanline rasterizer with z-buffer, simple PBR fallback shading, wire/uv/normal/material-id/section is modest and fully under our control. |
| RD-04 | Spike | Standard Vulkan offscreen rendering on C++ side is routine, but **VROOOM is v0.5, experimental, not CTS-conformant, Linux/Android-only**. Spike must prove: loading VROOOM as ICD, headless/offscreen rendering, shader compilation via Cranelift for our GLSL subset, multi-threaded tiles, readback, and speed/memory versus Lavapipe and the fallback. Always keep backend optional behind `auto`. |
| RD-05 | Spike | Provisional targets (≤300 ms @512, ≤1.2 s @1024 for 150k tris) are guesses until measured. Condition: M0 benchmark across VROOOM/Lavapipe/rasterizer; persistent-context behavior measured in MCP mode. |
| RD-06 | Conditional | Basic sun+ground+AO-lite is feasible; quality/performance trade-off especially on CPU Vulkan (shadows and SSAO multiply fragment cost). Condition: keep presets small and allow disabling expensive passes. |
| RD-07 | Deferred | Turntables are cheap but non-essential; ray-query baking on CPU is slow and VROOOM's RT support is immature — post-v1. |

### 3.6 Game asset operations

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| GA-01 | Conditional | Decimation with UV preservation is solved technology (`meshoptimizer` MIT or QEM simplifier) but quality/feature preservation (silhouette, small parts, UV seams) needs tuning. Condition: fixture-based quality checks, not only triangle counts. |
| GA-02 | Viable | Box uses bounds; convex hull via standard 3D hull algorithm; mesh proxy is the simplified/decimated mesh. |
| GA-03 | Viable | Budget rules feed both `expect` and validation; single implementation shared (VL-04). |
| GA-04 | Viable | Triangulation (ear clipping or library), winding checks, and n-gon policy are well understood; glTF validator gives objective acceptance. |
| GA-05 | Viable | Sockets already map to empty nodes; transforms straightforward. |

### 3.7 Validation

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| VL-01 | Viable | Formatter over rule results; compact report easy to test. |
| VL-02 | Viable | All listed checks are deterministic geometry/attribute scans; boundary/non-manifold treated as warnings per MD-07. |
| VL-03 | Viable | Profiles are static threshold tables, overridable per call/document. |
| VL-04 | Conditional | Measurements are easy; contact/interference needs BVH triangle-triangle tests with tolerance semantics (touching vs intersecting) to avoid false positives on coplanar faces. Condition: define tolerances, start with bbox/BVH broad phase. |
| VL-05 | Deferred | JSON is trivial once rules exist; kept `Could` to limit schema surface until CI asks for it. |

### 3.8 Interchange

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| IO-01 | Viable | glTF 2.0 is well specified; tinygltf (MIT) for writing/reading or a small custom writer; supported subset documented. Risk: glTF has many edge cases (sampler/texture ownership, KHR extensions) — validate with Khronos validator and Godot. |
| IO-02 | Viable | cgltf/tinygltf import, flatten into objects; unsupported extension warnings. |
| IO-03 | Viable | OBJ/STL/PNG are simple text/binary formats with mature single-header parsers/writers. |
| IO-04 | Viable | JSON/binary document format with version field; serializer/deserializer tested for hash-equal round trip. |
| IO-05 | Viable | Temp-file + rename atomic writes and path checks are standard. |
| IO-06 | Deferred | FBX is proprietary-ish, complex, and legally/technically costly (no permissive robust C++ writer); USD/`.blend`/CAD formats add large scope. Revisit after v1; optional Blender bridge is an escape hatch. |

### 3.9 Non-functional

| ID | Verdict | Rationale, condition, or mitigation |
|---|---|---|
| NF-01 | Spike | All numbers are provisional; measurement needed on reference hardware across kernel ops, export, and both renderers. Condition: benchmark harness exists in M0–M1; targets locked in spec v0.2. |
| NF-02 | Viable | Realistic for ≤500k tris; enforce allocation budgets and texture limits explicitly. |
| NF-03 | Conditional | Determinism is a discipline: ordered containers, stable sort, no pointer-order serialization, fixed thread-partitioned rendering in fallback. Vulkan previews are tolerance-checked, not byte-exact. Condition: enforce in code review + hash tests. |
| NF-04 | Viable | Standard C++ hardening: no exceptions across boundaries, fuzz targets, ASan/UBSan CI, transactional state. |
| NF-05 | Conditional | Linux x86-64 primary is easy; Windows/macOS support with fallback rasterizer is `best effort` and needs CI runners/time. Condition: keep platform-specific code only in file/process/Vulkan-loader layers. |
| NF-06 | Viable | Interpreter sandbox + resource limits + schema-validated MCP input + canonical path checks; no dynamic code execution. |
| NF-07 | Viable | Process requirement; achievable with module layout and CI from M1. |
| NF-08 | Viable | FetchContent/vendor with pinned versions; default build excludes Vulkan and Rust. Build time target is comfortable for a C++ project of this size. |
| NF-09 | Spike | The key product assumption — a zero-shot agent performs well from a small `SKILL.md` — must be measured, not assumed. Condition: build evaluation harness + task set early (M1/M2), run ≥2 models, feed failures into docs/errors. |
| NF-10 | Viable | MIT or Apache-2.0 with a dependency inventory; clean-room discipline documented. Verify licenses of all selected libraries in M0. |

## 4. Risk register

| ID | Risk | Likelihood | Impact | Mitigation / trigger |
|---|---|---|---|---|
| R1 | Scope creep toward "full Blender" | High | High | Enforce non-goals and MoSCoW; every new idea becomes `Could`; ship M1 vertical slice before breadth |
| R2 | VROOOM immaturity (bugs, conformance gaps, API change) | Medium | High | Backend abstraction + automatic fallback; pin version; spike S1; never block core features on Vulkan |
| R3 | Mesh kernel complexity (bevel/loopcut/booleans/selectors on messy game meshes) | High | High | Half-edge invariants + fuzz tests first; proven libs for booleans/UV/decimation; phase op list; tolerate open meshes |
| R4 | UV unwrap quality/performance | Medium | Medium | Use xatlas; fixture-based coverage/overlap tests; expose seam control in language |
| R5 | C++ development velocity slower than planned | Medium | Medium | Small modules, few deps, vertical slice early; avoid premature optimization; clang-format/tidy + tests |
| R6 | Agent confusion / poor zero-shot performance | Medium | High | Spec-first + `SKILL.md` token budget; error-message suggestions; continuous agent eval (NF-09); tool schema lint |
| R7 | Performance targets missed (Vulkan startup, snapshots, UV) | Medium | Medium | Measure in M0/M1; keep persistent server; copy-on-write snapshots; revise provisional targets visibly |
| R8 | Determinism broken by hash maps/threading | Medium | Medium | Ordered containers for observable outputs; sorted serialization; CI hash tests across runs/threads |
| R9 | GPL contamination from Sculta/reference material | Low | High | Clean-room rule CN-05; no copying code/docs/assets; provenance checklist in PRs |
| R10 | Tool schema bloat erodes G1 | Medium | Medium | CI token budget (AI-02); new capability goes into language or existing tool fields; `spec` for docs |
| R11 | glTF export incompatibilities with engines | Medium | Medium | Khronos validator in CI; round-trip tests; real Godot/Unity import smoke tests |
| R12 | FBX demand from users | Medium | Low | Document GLB-first; optional Blender bridge or FBX as post-v1 `Could` (IO-06) |

## 5. Required spikes (before M1 commitments are frozen)

| Spike | Question to answer | Output | Time-box |
|---|---|---|---|
| S1 — Renderer bake-off | VROOOM vs Lavapipe vs built-in rasterizer: cold/warm time, RSS, output quality, headless setup, stability on a 150k-tri fixture | Benchmark table; default backend decision; final RD-05/NF-01 targets | 2–3 days |
| S2 — Geometry libraries | `manifold` booleans on game-like solids; `xatlas` unwrap quality; `meshoptimizer`/QEM decimation UV preservation; licenses | Integration notes + prototype results | 2–3 days |
| S3 — Kernel prototype | Half-edge mesh + 3 selectors + extrude/inset/bevel/subdivide on box/cylinder/open plane with invariant checks | Feasibility evidence and invariant test suite starting point | 3–5 days |
| S4 — Agent eval harness | Can an agent build a simple wall module from draft `SKILL.md` with 8 stub tools? Token/tool-call counts | Baseline evals, `SKILL.md` v0 findings | 1–2 days |
| S5 — glTF round trip | Write hierarchy + materials + texture GLB, validate with Khronos validator, import in Godot and re-import in hypr3d | Validated pipeline choice (tinygltf vs cgltf vs custom) | 1–2 days |

## 6. Open decisions

| ID | Decision | Options | Recommendation | Blocks |
|---|---|---|---|---|
| D1 | Project license | MIT / Apache-2.0 | **Apache-2.0** (explicit patent grant; compatible with VROOOM/libs) or MIT for simplicity | NF-10, repo setup |
| D2 | Role of Vulkan/VROOOM | Default PBR backend vs optional high-quality backend | **Optional backend with `auto` selection**, rasterizer always works; decide default after S1 | RD-03/04/05, M1 |
| D3 | Texture baking (AO/normal) in v1 | Include / defer | **Defer** to post-v1; keep MU-06 `Could` | MU-06, RD-07 |
| D4 | FBX support | v1 / post-v1 via bridge | **Post-v1**; GLB first; optional Blender bridge if demanded | IO-06 |
| D5 | Platform support | Linux only / Linux + best-effort Windows/macOS | **Linux x86-64 primary, fallback builds elsewhere** | NF-05, CI budget |
| D6 | Sculta script compatibility | None / "documented differences" / near-drop-in | **Superset syntax with documented differences**, not guaranteed bug-for-bug compat | LN-01 |
| D7 | `Should` items slipping | Fixed v1 / allow slip | Allow `Should` items to slip to post-v1 with a recorded decision; `Must` never slips silently | Release plan |

## 7. Specification quality notes

The requirements baseline is testable overall, but these points must be tightened in spec v0.2 after spikes:

1. **Numbers:** performance (`NF-01`, `RD-05`), memory (`NF-02`), learnability (`NF-09`), and UV overlap tolerance (`MU-05`) are provisional until benchmarked.
2. **Language limits:** exact statement/face/list/macro/memory/time limits (`LN-08`) should be listed in one table in the language spec.
3. **Selector semantics:** define behavior on boundaries, non-manifold edges, zero-area faces, and multi-material junctions (`LN-04`, `MD-07`).
4. **Boolean contract:** state guaranteed inputs (closed manifold solids) and the exact behavior on invalid inputs (`MD-06`).
5. **Rename/reparent rules:** spelling out reference updates and rejection cases (`AI-03`, `MD-08`).
6. **Observations:** define field names and size thresholds for compact responses (`AI-05`).
7. **Validation rules:** exact thresholds per profile (`VL-03`) and severity taxonomy.
8. **Compatibility:** a short "differences from Sculta-Pipe" table (`LN-01`).

## 8. Conclusion

All 56 `Must` requirements are viable or viable-with-conditions; the five `Spike` items (VROOOM/Vulkan backend, render/performance targets, booleans/library choices, GBNF sync, agent learnability) are investigations, not known blockers. The project is **feasible if scope is kept to the stated non-goals** and the M0 spikes are completed before M1 commitments are frozen.

Recommended next steps:

1. Resolve open decisions D1–D7 (at minimum D1, D2, D3).
2. Run spikes S1–S5 and record outcomes next to this document.
3. Freeze language specification v0.1 + 8 tool schemas + `SKILL.md` draft.
4. Begin M1 as a vertical slice: document + primitives + bevel/extrude + material + raster preview + GLB export + CRUD tools + tests.
