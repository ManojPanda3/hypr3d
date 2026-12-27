# Project Charter — hypr3d

| Field | Value |
|---|---|
| Project | hypr3d |
| Document status | Baseline v0.1 (draft for review) |
| Date | 2026-12-27 |
| Implementation language | C++20, CMake |
| Primary consumers | AI coding agents (via MCP / CLI) and game developers |
| Reference product | Sculta (`wrong-nebula/sculta`, GPL-3.0) — behavioral reference only, clean-room implementation |

## 1. One-liner

**hypr3d** is a headless, CPU-first, deterministic **game-asset modeling engine** that lets an AI agent create, edit, inspect, render, validate, and export mid-size 3D game assets (cars, buildings, kit modules, props) through **8 small tools** and one pipe-style scripting language, **Hypr-Pipe**.

## 2. Problem

AI agents can already generate 3D assets, but the two common routes both fit mid-size game assets poorly:

1. **Headless Blender (`bpy`)** is powerful but heavy (hundreds of MB, slow cold start), its API is enormous and easy to misuse, scripts are verbose and token-hungry, and failures are often silent or late.
2. **Sculta** proved that a tiny, fast, tool-driven engine with a compact declarative pipe language works extremely well for agents — but it is designed around **strict, watertight, CAD-style solids** and small exact parts. Game assets of mid-size are different:
   - meshes are routinely open, single-sided, or composed of interpenetrating sub-meshes (no watertight gate);
   - UVs, PBR materials, textures, and multi-material slots are first-class;
   - non-destructive modifiers, hierarchy, linked instances, pivots, sockets, LODs, and collision proxies matter;
   - "done" means *shippable for a game* (topology, UVs, budgets, normals, naming, export), not just a valid solid.

The gap: **an agent-first engine for mid-size game assets**, with a tool surface small enough not to confuse the model, and a language expressive enough to model real things without pretraining.

## 3. Goals

| ID | Goal | How we know it is met |
|---|---|---|
| G1 | **Confusing-free agent surface** | ≤ 8 tools total; definitions ≤ 1,500 `o200k` tokens; zero-shot agent builds demo assets using only `SKILL.md` + tool results |
| G2 | **Expressive, learnable language** | Hypr-Pipe is a superset of Sculta-Pipe syntax plus selection algebra, modifier stacks, UV/material/game ops; errors are self-describing; on-demand `spec` topics |
| G3 | **Game-ready modeling** | Primitives, direct mesh editing, modifiers, UV unwrap/pack, PBR materials with textures, hierarchy/instances, LODs, collision proxies, budgets |
| G4 | **Fast verify loop** | Deterministic CPU previews in multiple diagnostic modes + game-readiness lint; no GPU required |
| G5 | **Clean interoperability** | GLB/glTF-first export and import with hierarchy, materials, textures, UVs, normals; OBJ/STL/PNG; native document save/resume |
| G6 | **Compact, portable, headless** | Single `hypr3d` binary, CLI + MCP server, Linux x86-64 primary, deterministic core, permissive license |

## 4. Target assets

- **Vehicles and vehicle parts** — car body shells, wheels, bumpers, lights, interiors.
- **Buildings and modular kits** — walls, windows, doors, roofs, stairs, facade modules.
- **Mid-size props and hard-surface assets** — furniture, crates, machines, street furniture.

Not targeted:
- Very small precision mechanical/CAD parts (Sculta's strength).
- Film-quality sculpted hero assets, characters, or photoreal production assets (Blender's strength).

## 5. Non-goals for v1

Sculpting, rigging/armatures/skinning, animation, physics/simulation, texture painting, procedural node-graph shading, photoreal path tracing, a desktop GUI viewport, native `.blend` support, day-one FBX export, texture baking (normal/AO). Some of these are post-v1 candidates (see the requirements `Could` items and roadmap).

## 6. Design principles

1. **Names, not indices.** Every entity is addressed by a stable string path/name; agents never count vertices or faces by index.
2. **One language everywhere.** `create` and `update` take Hypr expressions; `run` takes Hypr programs. All compile to the same atomic `DocOp` IR.
3. **CRUD is the default, `run` is the escape hatch.** Simple edits use `create`/`read`/`update`/`delete`; parametric multi-object builds use `run`.
4. **Atomic by default.** Every mutating call either applies completely or rolls back the document.
5. **Progressive disclosure.** Tool schemas stay tiny; depth lives in `spec(topic)` and a compact `SKILL.md`.
6. **Game-valid, not watertight-only.** Open geometry is allowed; manifoldness is a configurable warning, not a hard gate.
7. **Deterministic core.** Stable ordering, stable IDs, deterministic geometry/export; rendering is deterministic for the fallback rasterizer and tolerance-checked for Vulkan.
8. **Clean-room.** Sculta is GPL-3.0; hypr3d reuses its *public language ideas and ergonomics*, not its code, documentation text, or assets.
9. **Boring, proven building blocks.** Use focused permissive libraries for hard sub-problems (booleans, UV unwrap, decimation, glTF) instead of writing everything from scratch.

## 7. Stakeholders and users

| Role | Interest |
|---|---|
| Project owner | Direction, scope trade-offs, license, final acceptance |
| AI agents (primary user) | Small, predictable tool surface; clear docs; fast feedback; recoverable errors |
| Game developers | Engine-ready export, budgets, UV/PBR quality, LODs/collision, reproducible assets |
| Maintainers | Modular C++ codebase, tests, clear specs, low-risk dependencies |

## 8. Baseline deliverables

1. Baseline documentation — charter, architecture overview, glossary (this folder).
2. Requirements — numbered functional and non-functional requirements with priorities and acceptance criteria.
3. Viability analysis — feasibility verdict per requirement, risks, spikes, open decisions.
4. Software specification presentation — `docs/software-specification.html` (slide deck, self-contained).

## 9. Success criteria for the first usable release (draft)

- All 8 tools work through both CLI and MCP with identical behavior.
- A zero-shot agent, given only `SKILL.md`, can produce a multi-part building module and a car body study, validate them, render a quad preview, and export a GLB that loads in a glTF validator and Godot/Unity.
- All `Must` requirements pass their acceptance checks; `Should` items are either done or explicitly deferred.
- CI runs unit, script, golden-image, and agent-eval suites; no sanitizer failures on the fuzz corpus.
- Performance targets are measured and recorded (see NF-01 in the requirements).

## 10. Assumptions and dependencies

- Development and primary runtime: Linux x86-64, C++20 compiler (GCC/Clang), CMake ≥ 3.20.
- Optional high-quality preview backend: Vulkan via Google VROOOM (CPU ICD, experimental, Linux/Android, Apache-2.0) with Lavapipe or a hardware GPU ICD as alternatives.
- Candidate libraries: glm, manifold, xatlas, MikkTSpace, stb_image, tinygltf/cgltf, nlohmann/json, Catch2 (all permissive; exact selection in M0).
- VROOOM is experimental and not Khronos-conformant at the time of this baseline; it must never be a build or runtime requirement.
