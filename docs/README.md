# hypr3d Documentation

Status: **baseline v0.1 draft** · 2026-12-27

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
| Repository scaffold | C++17 CMake project with static lib `hypr3d_lib`, executable `hypr3d`, CTest smoke test |
| Documentation | This baseline, requirements, viability analysis, specification deck |
| Language (`Hypr-Pipe`) | Designed on paper; not implemented |
| Mesh kernel / scene document | Designed on paper; not implemented |
| Renderer | Dual-backend design (Vulkan offscreen via VROOOM / fallback rasterizer); not implemented |
| Agent tools (8) | Contract defined; not implemented |

## Source layout (current)

```
.
├── CMakeLists.txt
├── include/hypr3d/hypr3d.hpp
├── src/hypr3d.cpp
├── src/main.cpp
├── tests/
└── docs/
```

The target module layout for implementation is described in [baseline/architecture-overview.md](baseline/architecture-overview.md#target-source-layout).
