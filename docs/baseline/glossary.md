# Glossary

| Term | Meaning |
|---|---|
| **Agent tool** | One of the 8 operations exposed to AI agents over MCP or CLI: `create`, `read`, `update`, `delete`, `run`, `render`, `export`, `spec`. |
| **Atomic mutation** | A mutating tool call either applies completely or leaves the document unchanged (rollback on any error or failed assertion). |
| **Blender / `bpy`** | Desktop DCC and its Python API; the heavyweight reference point for 3D modeling. |
| **Clean-room** | Implementation written from a public specification/behavior without copying GPL-licensed source, docs, or assets. |
| **Collision proxy** | Simplified geometry (box, convex hull, mesh) exported for physics/collision use. |
| **CRUD** | Create, Read, Update, Delete — the default tool workflow. |
| **DocOp IR** | Internal intermediate representation of document mutations; every tool and language construct compiles to it. |
| **Document** | The session's scene database: collections, objects, mesh data, materials, images, settings. Saved as `.hypr3d`. |
| **Entity** | A named object in the document (object, collection, material, image, modifier) referenced by a stable string path. |
| **Evaluated mesh** | The result of applying an object's modifier stack to its base mesh. |
| **GBNF** | Grammar format for constrained decoding (llama.cpp / XGrammar / vLLM); exported by `spec`. |
| **GLB / glTF** | Primary interchange format (binary glTF 2.0 / JSON glTF); the primary deliverable for game engines. |
| **Half-edge mesh** | Mesh data structure storing adjacency for topology-aware selection and editing. |
| **Hypr-Pipe** | hypr3d's scripting language: a superset of Sculta-Pipe adding selection algebra, modifier stacks, UV/material/scene/game ops. |
| **ICD** | Vulkan Installable Client Driver — a driver loaded at runtime by the Vulkan loader (e.g. VROOOM, Lavapipe, a GPU driver). |
| **Linked instance** | An object that references shared mesh data; multiple instances export as nodes sharing one mesh. |
| **Lint / validation** | Static/geometric game-readiness checks exposed through `read(checks: true)` and shared with `expect(...)`. |
| **LOD** | Level of detail — lower-resolution variants of a mesh for distance rendering. |
| **Mid-size asset** | Asset class between small CAD parts and hero/film assets: vehicles, buildings, kit modules, props. |
| **Modifier stack** | Ordered, named, non-destructive operations (bevel, mirror, solidify, subsurf, boolean, …) evaluated on top of a base mesh. |
| **MoSCoW** | Priority scheme: Must, Should, Could, Won't. |
| **Observation** | Compact structured result of a tool call: changed entities, stats (tris/verts/bbox), warnings, measurements. |
| **Progressive disclosure** | Keeping always-on schemas/docs tiny and loading deeper reference on demand via `spec(topic)`. |
| **PBR** | Physically based rendering/material model (base colour, metallic, roughness, normal, emissive, occlusion, alpha). |
| **Profile** | Named validation preset with thresholds (e.g. `prop`, `vehicle`, `building`, `kit`). |
| **Sculta** | Reference agent-first 3D modeling engine (`wrong-nebula/sculta`, GPL-3.0) focused on watertight CAD-style solids. |
| **Selector algebra** | Declarative geometric/topological selection of faces, edges, and vertices, combined with set operators. |
| **SKILL.md** | Compact agent skill document (≤ ~4k tokens) sufficient for zero-shot use of hypr3d. |
| **Socket** | Named empty/marker on an object (e.g. wheel positions, attachment points) exported as a node. |
| **SPIR-V** | Binary shader format consumed by Vulkan. |
| **Texel density** | Pixels of texture per metre of surface area; a UV quality metric. |
| **Transaction** | Snapshot-based unit of change supporting checkpoint, undo, redo, rollback, reset. |
| **VROOOM** | Google's experimental CPU-based Vulkan 1.4 ICD written in Rust (Vulkan Rust Out-of-Order Machine); an optional rendering backend. |
| **Won't (v1)** | Explicitly out of scope for the first release. |
