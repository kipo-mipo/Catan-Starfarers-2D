# Hex Board Editor

Build from the repository root (the existing Visual Studio configuration):

```powershell
cmake --build build --config Debug
.\build\Debug\BoardEditor.exe
# Or start with a sample:
.\build\Debug\BoardEditor.exe assets/boards/classic.json
ctest --test-dir build -C Debug --output-on-failure
```

For a fresh checkout, configure first with `cmake -S . -B build` using an
installed MSVC toolchain. Dependencies are vendored; builds require no download.
`MyGame` remains a separate executable and does not link the editor or ImGui.
`-DBUILD_BOARD_EDITOR=OFF` excludes the desktop editor; BoardCore remains usable.

## Controls

- **Place hex**: left-click a preview on the canvas. Existing hexes are protected
  from duplicate placement. **Delete hex** removes the clicked hex.
- **Select**: click a face, corner, or boundary; corners have picking priority.
  The dedicated **Select vertex / Select edge** tools limit the kind picked.
- **Inspector**: edit hex type/name or a vertex/edge label. Vertex and edge
  inspectors list touching hexes and generated IDs. Select a sector's node to
  inspect it or **Remove sector**. Old hex starting flags can be cleared here;
  they are legacy metadata, not node sectors.
- **Middle-button drag** pans. **Mouse wheel** zooms around the pointer.
  **Fit board** frames the layout. Coordinate/vertex/edge overlays can be toggled.
  Coordinate text hides at very small zoom levels to remain legible.
- **Place node sector**: choose **Starting planet sector**, **One-star sector**,
  or **Two-star sector**, then click an existing node. It must touch exactly
  three hexagons and cannot already hold a sector. Its three-hex footprint must
  neither overlap nor share an edge with another sector's footprint, regardless
  of type. At least one empty hex coordinate must separate them; missing hexes
  count as empty separation. Markers use `SP`, `*`, and `**`, with corresponding
  footprint shading. Markers remain selectable with the vertex overlay hidden.
- **Create wormhole**: click two existing nodes. Sector nodes and their three
  directly edge-connected neighbors are blocked (shown red with this tool).
  Hex centers and edge midpoints cannot be endpoints. A sector also cannot be
  placed if it would block an existing wormhole: remove that connection first.
  Select a wormhole in the sidebar to inspect or remove it.
  A pending connection can be cancelled; changing tools also cancels it.
- **File > New / Open / Save / Save As**: Open and Save As use a simple path
  dialog. Paths are relative to the process working directory unless absolute.
  Parent directories must already exist. Existing Save As targets need an
  overwrite confirmation. Unsaved changes are protected on New, Open, and Quit.
- **Validate board** reports structural errors and warnings. A disconnected
  shape or missing starting sector is allowed; no balancing rules are applied.

Remove a sector before deleting any of its three supporting hexes; the editor
rejects that deletion with an explanation. Other hex deletions rebuild topology
immediately. Properties on surviving shared
vertices/edges remain. Orphaned properties and connections whose endpoints
disappear are removed, with status feedback. There is no undo in this milestone.
Malformed Open operations leave the current board intact. A failed save retains
the dirty flag and preserves the existing destination file.

## Architecture and C++ concepts

`BoardDefinition` is plain setup data. `BoardTopology` derives connectivity and
exposes const views; it has no SDL or ImGui dependencies. `BoardValidator` checks
the definition and returns errors/warnings, to which a future game can append
its own checks. `BoardSerializer` owns JSON and file I/O. It throws descriptive
exceptions on invalid input; the editor catches them and displays the message.

`HexCoord` and `VertexCoord` use C++20's defaulted `operator<=>`. The compiler
provides value comparisons, allowing coordinates to be keys in `std::map` and
`std::set`. Ordered containers make node/edge generation deterministic. Numeric
IDs index topology vectors; editing may change them, so never save them.

For each axial hex `(q,r)`, the integer center is `(2*q+r,3*r)`. Adding the six
specified corner offsets produces shared coordinate keys directly. A canonical
`EdgeKey` sorts its endpoint coordinates, deduplicating a boundary regardless of
which hex contributed it. The renderer maps vertex coordinates to world space
as `(sqrt(3)/2*x,y/2)`, then applies the same double-precision camera used by
hit-testing. Hex picking uses fractional axial coordinates and cube rounding.

`BoardLocation` is a `std::variant<HexCoord, VertexCoord, EdgeKey>` used for editor
selection: one value holds exactly one coordinate type. `std::get_if` safely
checks which alternative is stored. Wormhole endpoints are now plain
`VertexCoord` members, so C++ cannot accidentally assign a hex or edge to them.
`SectorDefinition` stores a node coordinate and a strongly typed `SectorType`
enum. Both are lightweight setup data; ordinary topology remains independent
of these placement rules. `BoardValidator` derives the sector footprints from
node adjacency and checks spacing before accepting edits or JSON. The same
validator checks sector/wormhole conflicts in either placement order.

Wormholes are explicit links in a separate collection. The format disallows
self-links and repeated endpoint pairs (including reversed pairs). These are
storage constraints, not movement rules; direction/cost/turn behavior is TODO
for the game. Ordinary neighbor lists never include wormholes.

`EditorApp` owns SDL/ImGui resources and releases them in its destructor, including
when initialization throws partway through (RAII). The main loop forwards SDL
events to ImGui, builds panels and the canvas, and renders through the official
SDL3 + SDL_Renderer3 backends. Canvas drawing uses ImGui's draw list, which the
SDL renderer backend submits through SDL's 2D pipeline.

## JSON format v2

See `assets/boards/classic.json` and `radial.json` for existing layouts. The new
`sectors.json` shows all three sector types with legal spacing and a node-to-node
wormhole. These are sample layouts, not gameplay implementations or balanced maps.

```json
{
  "version": 2,
  "name": "Example",
  "hexes": [
    {"coord": {"q": 0, "r": 0}, "type": "sector", "name": "Home", "startingSector": false}
  ],
  "vertices": [{"coord": {"x": 0, "y": -2}, "label": "North"}],
  "edges": [{"a": {"x": 0, "y": -2}, "b": {"x": 1, "y": -1}, "label": "Route"}],
  "connections": [
    {"type": "Wormhole", "from": {"kind": "vertex", "coord": {"x": 0, "y": -2}},
     "to": {"kind": "vertex", "coord": {"x": 0, "y": 2}}}
  ],
  "sectors": []
}
```

Sector entries look like `{"node":{"x":1,"y":-1},"type":"StartingPlanet"}`;
the other type strings are `OneStar` and `TwoStar`. A saved sector's node must
exist with three surrounding hexes. Arrays of custom properties act as coordinate-keyed
tables, not generated adjacency. All shown top-level fields are required, with
empty arrays allowed. Duplicate JSON keys and duplicate property keys are
rejected; endpoint pairs are canonicalized during loading. Unknown additional
fields are ignored and are not preserved when saved.

The loader also accepts v1 boards without node sectors and applies current
validation to their wormholes. Legacy hex/edge endpoints are rejected with an
explicit message; there is no unambiguous node conversion. Legacy hex starting
flags are preserved as metadata, without inventing a sector position. Saving
always writes v2 so old editors will not silently discard node sectors.

Format limits: 10,000 hexes, axial components within +/-1,000,000, 16 MiB JSON,
and nesting at most 32 levels. These keep integer math safe and input bounded.
Coordinates/version must be JSON integers, not fractional numbers or strings.
Unused vertex/edge properties load with warnings so the reusable library can
preserve them. Generated IDs and adjacency are never persisted. Save writes a
complete sibling temporary file and then replaces the destination (using the
Windows replacement API where standard rename cannot replace existing files).

The game can link `BoardCore`, call `BoardSerializer::load(path)`, then construct
`BoardTopology(definition)` without loading SDL or the editor UI.

## Verification and remaining work

Verified on Windows/MSVC Debug for this milestone: both executables build, all
five CTest suites pass, and both applications launch.
Live editor checks exercised visual placement of three adjoining hexes, the
three-hex vertex inspector, deletion with adjacency refresh, Save As, New, and
Open of the saved board. A hidden render smoke test also rendered the classic
sample successfully. Existing lobby, button, settings, and identity tests pass.

`BoardTests` covers the seven requested cases, all six adjacency directions,
reciprocal node adjacency, node-only connections, malformed input, numeric bounds,
duplicate links/keys, safe save replacement, sample maps, and camera/picking math.
Sector checks cover all type pairs, both vertex orientations and all directions,
boundary/duplicate nodes, overlapping/touching footprints, exactly one empty
hex of separation, missing hexes, both wormhole endpoints, all three excluded
neighbors, removal of supporting hexes, persistence, and legacy compatibility.
The executable also supports `--smoke-test` to render four hidden frames and exit;
add `--screenshot build/editor.bmp` to capture the final frame. This render check
requires an available SDL video/renderer backend and does not simulate UI input.

Deferred: undo/redo, native file browser, direct coordinate relocation, editing
existing connection endpoints (remove/recreate for now), richer property schemas,
board generation, game integration, gameplay rules, networking changes, and mobile.
