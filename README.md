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
and tick **Auto-rotate** to spin the model. It triangulates faces and draws/reports the
matching triangle count, and falls back to a static render when WebGL is unavailable.

### Commands

| Command | What it does |
|---|---|
| `run <script.hypr\|-> [-o scene.hypr3d]` | Run a Hypr-Pipe script (use `-` for stdin) and save the scene. |
| `render <input> [-o out.png]` | Render a zlib-compressed RGBA PNG. Options: `--size N` (default 256), `--view iso\|front\|back\|left\|right\|top\|bottom\|quad`, `--mode shaded\|clay\|wire\|uv\|normals\|material_id\|section`, `--bg dark\|studio` (studio uses bright neutral lighting with a soft ground contact shadow), `--no-smooth` (flat normal shading), `--target NAME`, `--perspective`, `--transparent`, `--section-axis x\|y\|z`, `--section-pos N`. |
| `view <input> [-o out.html]` | Write a self-contained interactive WebGL HTML viewer (`--title`, `--size`) with orbit, pan, zoom, reset, and auto-rotate controls. |
| `export <input> <out>` | Export glb, gltf, obj, stl, stl_ascii, or native. Options: `--format`, `--target`, `--units`, `--triangulate`, `--z-up` (keep Z-up in glTF/GLB; default converts to Y-up), `--no-instance` (do not share identical meshes in glTF/GLB). glTF/GLB automatically share one mesh for identical translated copies; native export preserves per-face smoothing. |
| `inspect <input> [--json]` | Print unit, stats, materials, objects, and validation findings. |
| `check <input> [--json]` | Run validation checks; exits `1` when errors are found. |
| `spec [topic\|--list]` | Show specification text for a topic, or list topics. |
| `version` | Print the version. |
| `help [command]` | Show help (also `--help`, `-h`, or `hypr3d <command> --help`). |

Inputs can be a `.hypr` script, a native `.hypr3d` scene, an `.obj`, or an `.stl` model (scripts also work anywhere an input is accepted). Paths are always confined to the session root; use `--root DIR` to change it.

## Hypr-Pipe language highlights

- **Primitives and profiles**: `box`, `plane`, `circle`, `polygon`, `cylinder`, `cone` (including frustums via `top_radius`), `sphere`, `icosphere`, `torus`, `loft`, `revolve` (lathe), and `sweep`. For example, `loft("lofted", circles=[1, 1.5, 0.5], z=[0, 2, 4], sides=12)` stacks circular sections, `revolve("lathe", profile=[[0.5, 0], [1, 0], [1, 1], [0.5, 1]], segments=12)` revolves `[radius, z]` points, and `sweep("pipe", path=[[0, 0, 0], [0, 0, 2], [1, 0, 4]], radius=0.25, sides=8)` sweeps a circle along a path.
- **Procedural scripts**: multi-line `def name(args):` blocks and indented `for item in list:` loops, plus comprehensions.
- **Math and strings**: `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sqrt`, `pow`, `abs`, `min`, `max`, `floor`, `ceil`, `round`, `lerp`, `sign`, `pi`, `radians`, `degrees`; `str`, `len`, list/string indexing (negative indices supported), numeric `%` modulo, and `format` with `{0}`/`{}` placeholders or printf-style `%s`/`%d`/`%f`.
- **Scene metadata**: `profile("prop"|"vehicle"|"building"|"kit"|"cad")` selects validation thresholds; `intent("object", "seated")` records placement intent on that object for grounding checks.
- **CAD mode**: `cad()` (or `cad(watertight=true, strict=true)`) switches the document to the `cad` profile for solid-model scripts. Open boundary edges and non-manifold edges become validation errors, UV/material/grounding requirements are relaxed, and exports are blocked while CAD errors remain. Use `cad(false)` to leave the mode; scripts can still call `validate()` and `expect()` to assert solidity inline.
- **Shading**: `smooth("object")`, `flat("object")`, and `auto_smooth("object", angle=...)` (or `shade_smooth`/`shade_flat`) control stored per-face smoothing; native export preserves it, and `render --no-smooth` overrides it for a flat-shaded PNG.
- **Reuse and packaging**: `inst("copy", "prototype", position=[2, 0, 0])` creates a translated duplicate for repeated parts; identical translated copies share mesh storage in glTF/GLB export by default. `unwrap("object", pack=true, padding=0.05)` fits projected UVs into 0..1.

Runnable example (`scene.hypr`):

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
./build/bin/hypr3d run scene.hypr -o scene.hypr3d
./build/bin/hypr3d render scene.hypr3d -o studio.png --view iso --bg studio --size 768
./build/bin/hypr3d render scene.hypr3d -o flat.png --view iso --no-smooth
./build/bin/hypr3d view scene.hypr3d -o scene.html --title "Hypr3D scene"
./build/bin/hypr3d export scene.hypr3d scene.glb                 # Y-up, shared translated meshes
./build/bin/hypr3d export scene.hypr3d scene-zup.glb --z-up      # keep Z-up in glTF/GLB
./build/bin/hypr3d export scene.hypr3d scene-single.glb --no-instance
./build/bin/hypr3d export scene.hypr3d scene-native.hypr3d       # native preserves per-face smoothing
```

`--bg studio` renders on a bright neutral studio background with a soft contact shadow; `--no-smooth` is a render-time override, while `smooth`/`flat`/`auto_smooth` values are stored in the scene and preserved by native export.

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
