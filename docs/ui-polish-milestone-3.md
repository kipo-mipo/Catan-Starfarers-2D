# Popup controls and planet motion

For the current encounter, touch, lobby and automatic Flight behavior see [milestone 4](ui-mobile-milestone-4.md).

This milestone keeps CSF23, the centered board and the existing host transactions. The board editor, game rules and shared color palette are unchanged.

## Rolling a seven

The old `TurnPanel::reset` made six visible Steal buttons. Each update changed only the slots covered by the current roster, but rendering visited all six. In a two-player game, hiding the roller's slot left one real target and four unused buttons.

`TurnPanel::updateTargets` now joins the synchronized roster to public match players by ID. Only the pilot with the current steal decision gets rows. Missing players, the pilot and opponents with no cards are excluded. A row carries a copy of the public identity, the total card count and its button. If a different identity takes a row, the panel discards that row and the following buttons so a held press cannot transfer to another player. Revision changes and layout changes also cancel presses.

The panel submits the selected ID and immediately refreshes. A pending request or a resolved decision removes the targets. The host still picks a random card from the victim's private hand. Its existing `afterDiscards` path skips theft when all opponents are empty. There is no empty modal or client-side roll.

## Layout and interaction

`MatchLayout::centerPanel` takes a body width and height in logical units. A 64-unit header and 20-unit bottom margin surround the body. The session menu is 456 units wide overall, theft is 584, Build is 644 and the larger collections and trade composer are 724. Heights respond to the number of targets, report entries, trade replies, cards and encounter options. The largest view fits above the hand on a 720-unit canvas. SDL converts window events to logical coordinates before the panel subtracts the same viewport origin used to draw its controls.

The existing offline Barlow atlas supplies 28-unit titles, 20–22-unit headings, 18-unit body and button labels and 16-unit secondary labels. Wrapping uses measured glyph advances. No new assets, font dependencies or UI framework are required. Shared helpers draw player swatches, segmented capacity bars and scroll indicators. SpaceArt draws the equipment, construction and medal symbols.

- **Build / Upgrade** opens construction from two tiles. Ship type, site selection and confirmation remain on the map. Equipment rows use the existing cost, equipment capacity and purchase rejection queries. Shortages replace unavailable purchase buttons. The panel no longer prints unrelated transaction feedback.
- **Friendship** groups cards by owner. Public marker points, ordinary fame pieces, Scientist bonuses and permanent liberation medals have separate labels. Card names and effects come from `FriendshipCardRules`. The **Card abilities** tab shows the local actions when owned, including legal targets and confirmation for Helping Hand. Passive effects and limited-use status appear on the cards. A station's mandatory claim stays separate from inspection.
- **History** shows up to two private changes and four public events at once. Wheel over each list independently. Signed changes show only affected resources. The observer retains eight private changes and 64 public entries, newest first. If snapshots skip revisions, the display keeps the observer's combined description.
- **Trade** keeps left-click to add, right-click to remove and hand editing. The response view uses one row per player. Editing terms temporarily replaces the reply list. Supply and player submissions still use separate controls and the existing pricing and validation.
- **Other decisions** use illustrated choices, larger quantity controls, measured prompts and explicit confirmations. Escape and Close dismiss optional views. Required decisions stay modal. The hand remains visible, and only the trade editor accepts hand edits behind a popup.

## Rendering planets

The old oversized light texture, pale circle outline, decorative ring and white stroke are gone. `SpaceArt::planet` uses a hemisphere projected into SDL's 2D geometry pipeline. Its vertices have fixed positions and directional shading. At each latitude a periodic terrain strip supplies a brightness multiplier for the shared resource color. Interpolating adjacent samples as longitude changes makes features travel across the face and compress near the limb. No surface geometry extends beyond the silhouette.

The renderer draws only planets in the public setup. Stable axial coordinates set phase and a period of 20, 24, 30 or 40 seconds. `Game::update` advances a local double-precision clock modulo 120 seconds, a whole number of revolutions at every speed. It ignores negative or nonfinite deltas and caps a single step at 250 ms. New matches and departure reset the clock. Board revisions, camera motion and popups leave it running. The final board and tests can use a fixed presentation time.

The three immutable meshes cache projection, shading, terrain and triangle indices. Each visible world uses a bounded stack buffer and one geometry call for its surface. Below a seven-unit radius, only the coarse shaded shape remains. There is no per-frame texture creation, pixel readback, gameplay RNG draw or replicated animation state. The renderer draws labels, special requirements, liberation and discovery highlights, pieces and paths separately.

A local MSVC Debug probe measured the surfaces alone on a 1280×720 SDL software renderer at a 14-unit radius. After ten warm-up frames, four batches of 80 frames each averaged 0.87–0.99 ms per frame for 12 planets, 2.66–3.11 ms for 36 and 4.30–5.10 ms for 57. The probe timed the geometry calls and renderer flush, excluding the board, HUD, labels, presentation and screenshots. Whole-game performance depends on the device and rendering backend.

## Changed files

| Responsibility | Files |
| --- | --- |
| Layout, events and shared drawing | `include/Button.hpp`, `include/MatchLayout.hpp`, `include/MatchUI.hpp`, `src/MatchUI.cpp`, `include/Game.hpp`, `src/Game.cpp` |
| Popup behavior and HUD | `include/TurnPanel.hpp`, `src/TurnPanel.cpp`, `src/GameHUD.cpp`, `src/FriendshipPanel.cpp`, `src/PlayerTradePanel.cpp`, `src/EncounterPanel.cpp`, `include/StartingColonyPanel.hpp`, `src/StartingColonyPanel.cpp` |
| Planet surfaces and icons | `include/BoardRenderer.hpp`, `src/BoardRenderer.cpp`, `include/SpaceArt.hpp`, `src/SpaceArt.cpp` |
| Test registration | `CMakeLists.txt` |
| Tests under `tests/` | `FullMatchIntegrationTests.cpp`, `GameBoardIntegrationTests.cpp`, `MatchBoardTests.cpp`, `MatchSetupTests.cpp`, `MatchTurnTests.cpp`, `MatchUITests.cpp`, `SpecialPlanetIntegrationTests.cpp`, `TradeStationIntegrationTests.cpp` |

## Verification

The Windows MSVC Debug build succeeded. All 37 CTest cases passed in 103.05 seconds with five parallel workers. The visual review used software-rendered PNGs and the network tests used loopback connections.

Run from the repository root with an existing Debug build directory.

```powershell
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
git diff --check
```

The five StealLAN tests drive a remote pilot through a seeded seven, discards and a target click over real loopback sockets. They verify the selected ID, waiting clients, rapid clicks, pending confirmation, roster replacement and smaller-roster reset. MatchTurnTests covers the all-empty skip. GameBoardIntegrationTests exercises actual window coordinate conversion at 800×600, 1024×768, 1280×720 and 1600×900, independent history scrolling, modal input, construction, trading and Flight. The two-client board comparison fixes both presentation clocks to the same instant.

MatchUITests checks layout, typography, clock edge cases, tint, silhouette, moving terrain and repeatability. MatchSetupTests verifies the original palette, shaded resource hues and exact special overlay colors on the fully revealed board. MatchBoardTests uses a close-up fixture with a production disc and two special discs on Classic hexes. It checks that hidden regions stay static, the centers remain legible and the public data stays unchanged. The integration fixtures also cover actual discovery, liberation, station claims and full matches.

### Generated captures

CTest writes these local PNGs under `build/`. They are generated artifacts and can be regenerated after a clean checkout.

| View | Files |
| --- | --- |
| Seven | `steal-2.png` through `steal-6.png` |
| Construction and shortages | `seeded-match.png-build.png`, `seeded-match.png-upgrades.png` |
| Friendship | `trade-stations-collection.png`, `trade-stations-abilities.png`, `trade-stations-friendship.png` |
| Private changes and public events | `seeded-match.png-history.png`, `seeded-match.png-history-trade.png` |
| Trading | `trade-6-composer.png`, `trade-6-incoming.png`, `trade-6-responses.png`, `trade-6-counter.png` |
| Decisions | `seeded-match.png-bonus-selection.png`, `seeded-match.png-report.png`, `seeded-match.png-encounter.png`, `seeded-match.png-outcome.png` |
| Flight | `seeded-match.png-shortest.png` |
| Board and compact window | `seeded-match.png`, `seeded-match.png-compact.png` |
| Fixed-time close-ups with ice and pirate markers | `planets-0.png`, `planets-6.png` |

### Limits

The captures use SDL dummy video and software rendering. They do not establish hardware frame rates, physical high-DPI behavior, multi-device LAN performance or mobile usability. The embedded font still has an ASCII glyph set. Scrolling uses the mouse wheel and the bars indicate position. At small physical window sizes the entire logical composition scales down together.
