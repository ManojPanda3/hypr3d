# hypr3d

hypr3d is a headless, CPU-first C++20 game-asset modeling engine. It provides a readable command-line workflow for humans, an eight-tool JSON API for agents (over CLI or MCP), the Hypr-Pipe modeling language, mesh/primitive editing, validation, software rendering, an interactive HTML viewer, and native/glTF/OBJ/STL export.

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
```

## Quick start (human CLI)

Run from the repository root. Every path is confined to `--root` (default: current directory).

```bash
# 1. Run a Hypr-Pipe script and save the scene (.hypr3d)
./build/bin/hypr3d run examples/demo.hypr -o examples/demo.hypr3d

# 2. Inspect the scene and run validation checks
./build/bin/hypr3d inspect examples/demo.hypr3d
./build/bin/hypr3d check examples/demo.hypr3d

# 3. Render a PNG image
./build/bin/hypr3d render examples/demo.hypr3d -o examples/demo.png --view iso --size 768

# 4. Create a self-contained interactive 3D viewer and open it in your browser
./build/bin/hypr3d view examples/demo.hypr3d -o examples/demo.html --title "Hypr3D demo"
xdg-open examples/demo.html   # macOS: open examples/demo.html

# 5. Export to another format (format inferred from the output extension)
./build/bin/hypr3d export examples/demo.hypr3d examples/demo.glb
```

The interactive viewer is a single HTML file with no network dependencies: drag to orbit,
shift-drag or right-drag to pan, scroll to zoom, double-click (or **Reset view**) to reset,
and tick **Auto-rotate** to spin the model. It falls back to a static render when WebGL is
unavailable.

### Commands

| Command | What it does |
|---|---|
| `run <script.hypr\|-> [-o scene.hypr3d]` | Run a Hypr-Pipe script (use `-` for stdin) and save the scene. |
| `render <input> [-o out.png]` | Render a PNG. Options: `--size N`, `--view iso\|front\|back\|left\|right\|top\|bottom\|quad`, `--mode shaded\|clay\|wire\|uv\|normals\|material_id\|section`, `--target NAME`, `--perspective`, `--transparent`, `--section-axis x\|y\|z`, `--section-pos N`. |
| `view <input> [-o out.html]` | Write a self-contained interactive WebGL HTML viewer (`--title`, `--size`). |
| `export <input> <out>` | Export glb, gltf, obj, stl, stl_ascii, or native. Options: `--format`, `--target`, `--units`, `--triangulate`. |
| `inspect <input> [--json]` | Print unit, stats, materials, objects, and validation findings. |
| `check <input> [--json]` | Run validation checks; exits `1` when errors are found. |
| `spec [topic\|--list]` | Show specification text for a topic, or list topics. |
| `version` | Print the version. |
| `help [command]` | Show help (also `--help`, `-h`, or `hypr3d <command> --help`). |

Inputs can be a `.hypr` script, a native `.hypr3d` scene, an `.obj`, or an `.stl` model (scripts also work anywhere an input is accepted). Paths are always confined to the session root; use `--root DIR` to change it.

## Agent / automation interface (JSON)

The legacy agent interface is still available for scripts and MCP clients:

```bash
./build/bin/hypr3d --root /path/to/project tools
./build/bin/hypr3d --root /path/to/project mcp
./build/bin/hypr3d --root /path/to/project run '{"script":"box(1,1,1,name=\"crate\")"}'
./build/bin/hypr3d --root /path/to/project read '{}'
./build/bin/hypr3d spec language          # readable help
./build/bin/hypr3d spec '{"topic":"language"}'  # JSON envelope for agents
```

Tool subcommands (`create`, `read`, `update`, `delete`, `run`, `render`, `export`, `spec`) print one JSON envelope when given a JSON-object argument, matching the MCP server's tools: `create`, `read`, `update`, `delete`, `run`, `render`, `export`, `spec`. `tools` prints the JSON tool definitions and `mcp` runs the JSON-RPC server on stdin/stdout.

## Tests

```bash
ctest --test-dir build --output-on-failure
```

## Documentation

- [docs/README.md](docs/README.md) — specification deck, baseline design, and implementation status
- [skills/hypr3d/SKILL.md](skills/hypr3d/SKILL.md) — agent workflow guide
- [examples/demo.hypr](examples/demo.hypr) — stylized treasure chest demo asset (multi-material joined mesh, collision proxy, LODs)
- [NOTICE](NOTICE) — clean-room and dependency statement

## Layout

```
src/        C++ library sources and CLI entrypoint
include/    Public headers
tests/      CTest unit and black-box CLI/MCP tests
examples/   Demo Hypr-Pipe script
docs/       Design baseline, requirements, specification deck
skills/     Agent skill instructions
```
