# hypr3d Documentation

Status: **v0.1 implementation** · 2026-12-28

hypr3d is a headless, CPU-first C++ game-asset modeling engine for AI agents — an all-round alternative to Sculta focused on **mid-size game assets** (vehicles, buildings, kit modules, props) with **at most 8 agent tools** and the **Hypr-Pipe** language.

## Read in this order

| Order | Document | What it answers |
|---|---|---|
| 1 | [baseline/project-charter.md](baseline/project-charter.md) | Why hypr3d exists, goals, scope, non-goals, success criteria |
| 2 | [baseline/architecture-overview.md](baseline/architecture-overview.md) | Baseline modules, data model, agent surface, rendering strategy |
| 3 | [baseline/glossary.md](baseline/glossary.md) | Shared vocabulary used across the documents |
| 4 | [requirements/requirements.md](requirements/requirements.md) | Numbered functional, non-functional requirements and constraints |
| 5 | [requirements/viability-analysis.md](requirements/viability-analysis.md) | Feasibility verdict per requirement, risks, spikes, open decisions |
| 6 | [software-specification.html](software-specification.html) | **Slide-style specification deck** — open in a browser |

The presentation deck is a single self-contained HTML file (no network, no build step). Navigate with `←` / `→`, `Space`, `Home` / `End`, press `O` for the slide overview, `F` for fullscreen. Print to PDF works from the browser print dialog (landscape).

A copy of the deck also exists at [software specification deocument.html](software%20specification%20deocument.html) to match the filename requested in the original brief.

## Baseline status

| Area | State |
|---|---|
| Build and tests | C++20 CMake project with static lib `hypr3d_lib`, CLI executable `hypr3d`, and CTest unit + black-box integration tests |
| Documentation | Baseline, requirements, viability analysis, specification deck, agent skill guide |
| Language (`Hypr-Pipe`) | Implemented parser, evaluator, scripts, transforms, selections, UV/game helpers, and transactional history |
| Mesh kernel / scene document | Implemented primitives, editing, modifiers, booleans, validation, and session documents |
| Renderer | CPU rasterizer implemented (PNG output for object/material/uv/normal/ao/final/section views); optional Vulkan backend flag remains off by default |
| Agent tools (8) | Implemented over CLI and MCP: `create`, `read`, `update`, `delete`, `run`, `render`, `export`, `spec` |

## Source layout (current)

```
.
├── CMakeLists.txt
├── NOTICE
├── README.md
├── include/hypr3d/
├── src/
├── tests/
├── skills/hypr3d/SKILL.md
└── docs/
```

See the root [NOTICE](../NOTICE) for the clean-room and dependency/licence stance. The v0.1 implementation uses only the C++ standard library and CMake; optional Vulkan support is disabled by default.

The target module layout for implementation is described in [baseline/architecture-overview.md](baseline/architecture-overview.md#target-source-layout).
