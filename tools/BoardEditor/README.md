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

- **Board name and count**: enter a title without a count. The editor shows the
  current sector total below the name, and the lobby calculates the same total
  from the saved `sectors` array. Save to `assets/boards`, then use the host's
  **Refresh / Reload** button to update the lobby selection and count.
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
- **Starting tags**: choose `alpha`, `beta`, `gamma`, `delta`, `epsilon`, or
  `zeta` in **New tag** before placement, or select an existing starting node
  and use **Starting tag** in its inspector. Tags already used by other starting
  sectors are disabled. The placement tool suggests the next unused tag.
  Tags appear beside their sector markers on the canvas.
  A complete map requires at least **two** starting planet sectors, each with
  a different tag (therefore at most six). Validation and saving reject fewer
  than two, missing tags, duplicate tags, and unsupported tags. New or partially
  edited maps can still be edited; finish tagging/placing starts before saving.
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
- **Validate board** reports structural and setup errors and warnings. A
  disconnected shape is allowed; the minimum-start and unique-tag rules apply.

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

Starting tags are a strongly typed `StartingTag` enum, stored as an optional
value because non-starting sectors have no tag and old maps may need one chosen.
Validation defaults to **Complete** mode. **Editing** mode skips only the
minimum-start count and missing-tag checks so users can build or repair a map
incrementally; it still rejects duplicate/invalid tags and illegal placements.
Saving always requires Complete validation.

Wormholes are explicit links in a separate collection. The format disallows
self-links and repeated endpoint pairs (including reversed pairs). These are
storage constraints, not movement rules; direction/cost/turn behavior is TODO
for the game. Ordinary neighbor lists never include wormholes.

`EditorApp` owns SDL/ImGui resources and releases them in its destructor, including
when initialization throws partway through (RAII). The main loop forwards SDL
events to ImGui, builds panels and the canvas, and renders through the official
SDL3 + SDL_Renderer3 backends. Canvas drawing uses ImGui's draw list, which the
SDL renderer backend submits through SDL's 2D pipeline.

## JSON format v3

See `assets/boards/classic.json` and `radial.json` for existing layouts. The new
`sectors.json` shows all three sector types with legal spacing and a node-to-node
wormhole. These are sample layouts, not gameplay implementations or balanced maps.
`tagged-starts.json` is a complete v3 example with two uniquely tagged starts.
The older samples can be opened for editing but may need starting sectors/tags
added before they meet the new save requirements.

```json
{
  "version": 3,
  "name": "Example",
  "hexes": [
    {"coord": {"q": 0, "r": 0}, "type": "sector", "name": "", "startingSector": false},
    {"coord": {"q": 1, "r": 0}, "type": "sector", "name": "", "startingSector": false},
    {"coord": {"q": 1, "r": -1}, "type": "sector", "name": "", "startingSector": false},
    {"coord": {"q": 3, "r": 0}, "type": "sector", "name": "", "startingSector": false},
    {"coord": {"q": 4, "r": 0}, "type": "sector", "name": "", "startingSector": false},
    {"coord": {"q": 4, "r": -1}, "type": "sector", "name": "", "startingSector": false}
  ],
  "vertices": [{"coord": {"x": 0, "y": -2}, "label": "North"}],
  "edges": [{"a": {"x": 0, "y": -2}, "b": {"x": 1, "y": -1}, "label": "Route"}],
  "connections": [],
  "sectors": [
    {"node": {"x": 1, "y": -1}, "type": "StartingPlanet", "tag": "alpha"},
    {"node": {"x": 7, "y": -1}, "type": "StartingPlanet", "tag": "beta"}
  ]
}
```

Sector entries look like `{"node":{"x":1,"y":-1},"type":"StartingPlanet","tag":"alpha"}`;
the other type strings are `OneStar` and `TwoStar`. A saved sector's node must
exist with three surrounding hexes. Arrays of custom properties act as coordinate-keyed
tables, not generated adjacency. All shown top-level fields are required, with
empty arrays allowed except for the required starting sectors. Only starting
planet sectors may have `tag`, using one of the six lowercase strings.
Duplicate JSON keys and duplicate property keys are
rejected; endpoint pairs are canonicalized during loading. Unknown additional
fields are ignored and are not preserved when saved.

The loader also accepts v1/v2 boards for repair, retaining missing tags for the
user to choose explicitly, and applies current
validation to their wormholes. Legacy hex/edge endpoints are rejected with an
explicit message; there is no unambiguous node conversion. Legacy hex starting
flags are preserved as metadata, without inventing a sector position. Saving
always writes v3 so old editors will not silently discard tags. V3 input must
satisfy all completed-map rules, including the two-start minimum.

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
Tag tests cover all six choices, the minimum of two, duplicate/invalid/missing
tags, prohibited tags on other sector types, persistence, and legacy repair.
The executable also supports `--smoke-test` to render four hidden frames and exit;
add `--screenshot build/editor.bmp` to capture the final frame. This render check
requires an available SDL video/renderer backend and does not simulate UI input.

Deferred: undo/redo, native file browser, direct coordinate relocation, editing
existing connection endpoints (remove/recreate for now), richer property schemas,
board generation, game integration, gameplay rules, networking changes, and mobile.
