# Match UI and original artwork, milestone 1

## Playing a match

At 1280 × 720 the playable map occupies **904 × 546**, up from 760 × 390.
The top strip identifies you, the current decision player, public card totals
and VP. Hover over any player for the full name, equipment, colonies, ports,
ships, stations, fame and liberation medals. Player colors come from the
synchronized roster. The text uses a neutral backing so dark colors stay usable.

- Middle-drag the map to pan. Scroll over it to zoom around the cursor.
  **Fit Board** restores the full map. Hover over a visible planet to inspect it.
- Select a highlighted site during setup. The dock shows confirmation when
  the existing rules accept that selection. During Flight, select a ship and
  click adjacent nodes. Numbered steps show your preview. Use **Undo Step**,
  **Clear Route** or **Change Ship** before confirming.
- The right dock shows the phase, pilot order, production roll and current
  instruction. The lower controls change with the decision. **Players**
  opens negotiations during Trade & Build. **Report** or **Production**
  shows the production report. **Friendship Cards** opens the collection.
  Scroll over long reports or the collection to read more.
- Scroll separately over **Hand history** and **Public activity**. Hand
  changes use the same order and color as the five cards along the bottom.
  Discards and steal targets temporarily use this space when you must choose.
- Hover over a resource for the supply count. Highlighted cards show resources
  involved in the current selection. Click to trade during Trade & Build.
  **Pending** means no validated private hand is available yet.

## Resource cards and trading

During your Trade & Build opportunity, click an owned card to start an offer.
Click again to add another copy. The outlined card shows a selected quantity
beside the unchanged hand total. The dock places **You Receive** above
**You Give**. Click either row to add, including requests for cards you lack.
Right-click a selected type to subtract one. **Clear Selection** resets both
bundles. **Offer Trade** appears only for legal, affordable terms.

The supply overview lists the remaining cards and your current rates.
Choose **Supply** for a single exchange. Select the
payment from your hand or the Give row, then choose the resource to receive.
Check availability and the Merchant-adjusted cost before **Confirm Trade**.
Pilot 2 goes straight to Supply during their own opportunity.

**Players** shows the live offer. Its response list temporarily occupies the
history area so all five rows fit without covering the board. Each row has a
roster color, name, symbol and status. **Close** or Escape dismisses the
view locally. Reopen with the highlighted **Players** tab. Only the sender
can **Revise** or **Cancel Offer**. Other tabs remain available.

Recipients see the terms from their own perspective. Choose **Accept**,
**Decline** or **Counteroffer**. An unaffordable payment hides Accept locally.
Edit the counter, then **Send Counter**. Use **Withdraw** to retract consent
or **Replace** to change a counter. Only the initiator can **Review** a
counter and **Confirm Trade** beside one responder. This ends the offer for
everyone. A new exchange requires a fresh proposal. The completed notice
lasts 2.5 seconds and only actual hand changes pulse the resource cards.

## Layout and input

[MatchLayout](../include/MatchLayout.hpp) calculates the canvas from the
renderer output in pixels. At 1600 × 900 the board grows to 1224 × 726.
At 1024 × 768 the logical canvas is 1080 × 810, with tighter player and
resource rows. The minimum logical dimensions are 1080 × 720. The scale
preserves the window aspect ratio, apart from rounding. Small windows
scale down after the compact layout has taken effect. Larger windows cap
logical height at 900 in normal desktop aspect ratios.

The 376-unit rail contains a 352-unit local viewport. Specialist panels
keep their own controls inside it, with separate bottom navigation.
[Game](../src/Game.cpp) converts SDL events to logical coordinates first.
A settings modal consumes its closing event. In a match the rail, player bar
and hand are outside the board's half-open bounds. Only panel events get
translated by `MatchLayout::toDock`. Node and route picking use the same
board rectangle as the renderer, followed by camera handling.

A press and release must belong to the same surface and button. Crossing
between map and UI, leaving the window, losing focus or resizing cancels
held input. Tabs, visibility and revision changes invalidate stale presses.
A fitted board follows resizing. A manually moved camera retains its world
center and zoom. Lobby, settings and results keep their previous 1280 × 720
presentation. BoardEditor and BoardCore have no dependency on this HUD.

## Authority and presentation state

`TurnPanel::context` calls [LocalActionContext](../src/LocalActionContext.cpp).
Setup, trading, construction, movement, encounter and friendship controls
continue to use their existing permission, rejection and submission paths.
The UI resolves names from the synchronized roster. It keeps Pilot 1 and
Pilot 2 distinct, including supply-only opportunities. Required discard,
relief, encounter, card and negotiation decisions take priority over normal
waiting messages. Pending requests hide submission controls.

[GameHUD](../src/GameHUD.cpp) reads only `privateHand(localPlayerId)` for
resource composition, including on the host. Opponent hand sizes come from
public player records. Public planet activity describes a revealed disc.
It does not describe anyone's inventory. The existing observer holds up to
eight local changes and twelve public events. Only the public match setup
supplies revealed sector details. The card hit test uses the same `MatchLayout::card`
rectangles as rendering. Game routes clicks to TurnPanel, which owns local
drafts and submits typed requests. See [turn flow](turn-flow.md#player-trading)
for CSF22 authority and snapshot validation.

`Game::update` passes elapsed seconds to the HUD. A new committed revision
can refresh player and discovery highlights for 0.8 seconds. A changed
local count pulses for 0.55 seconds. Duplicate revisions only advance the
timers. Match transitions clear the HUD, observer and selection state.
Clicks, hover and route previews never award resources or reveal sectors.

## Art and font credits

The icons, planet details, pieces and backdrop are original procedural SDL3
artwork in [SpaceArt.cpp](../src/SpaceArt.cpp). No game artwork, interface
screenshots or external sprite packs are bundled. The resource palette is
shared by the hand and the board in [SpaceArt.hpp](../include/SpaceArt.hpp).
Sector colors, number discs, special overlays, wormholes and outpost slots
remain in [BoardRenderer.cpp](../src/BoardRenderer.cpp).

To extend the artwork, add a small drawing function or a reusable texture
in `art::initialize`. Keep icon geometry relative to the supplied rectangle
and board markers relative to the projected node. Only use public information
for board variants. The starfield and lighting textures are created once
per renderer. Flat space and vector facets still work if optional texture
creation fails. SDL releases associated textures when the renderer is destroyed.

[MatchUI](../src/MatchUI.cpp) provides text alignment, wrapping, panel drawing
and scoped clip restoration. The typeface is [Barlow Semi Condensed SemiBold](https://github.com/google/fonts/tree/main/ofl/barlowsemicondensed),
copyright 2017 The Barlow Project Authors, distributed under the
[SIL Open Font License 1.1](../assets/fonts/OFL.txt). The original TTF,
a baked printable ASCII atlas, its advances and an optional offline generator
are in [assets/fonts](../assets/fonts). Run `python assets/fonts/bake.py`
with Pillow 12.3 to regenerate the PNG and metrics together.

CMake embeds the committed PNG in MatchUI. SDL3 decodes it once during
initialization. Normal builds need neither Python nor a system font.
No runtime network access is needed for artwork. The working directory takes
priority for board and sector JSON. If it lacks `assets/boards`, the game
looks for both data sets beside the executable and up to two directories
above it, covering the usual CMake build layouts.

## Verification

From the project root with the existing MSVC configuration, run

```powershell
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

- `MatchUITests` checks desktop and compact bounds, input ownership at
  shared edges, coordinate transforms, readable glyphs and nested clipping.
- `GameBoardIntegrationTests` uses two SDL software renderers and real
  loopback peers. It checks five card accents and illustrations, recipient
  hands, revision-based feedback, resized clicks, hidden controls, setup,
  trades, construction, encounters, route confirmation, founding and restart.
- Station and special planet integration tests exercise docking, friendship
  choices, discovery, liberation and inspection. The two- and six-player
  full-match fixtures verify pilot roles, public convergence, private hands
  and victory. The six-player fixture also checks all six rendered swatches.
  The full-match simulations use a mix of controller requests and UI clicks.

CTest writes reproducible previews under `build/` using the fixture seeds.

| View | File |
| --- | --- |
| Starting placement | `seeded-match.png-selection.png` |
| Waiting for production | `seeded-match.png-waiting.png` |
| Trade & Build | `seeded-match.png-production.png` |
| Negotiation | `seeded-match.png-offer.png` |
| Composer and incoming offer | `trade-4-composer.png`, `trade-4-incoming.png` |
| Agreed and completed | `trade-4-accepted.png`, `trade-4-completed.png` |
| Two confirmations and a decline | `trade-4-responses.png` |
| Compact negotiation and counter review | `trade-6-responses.png`, `trade-6-counter.png` |
| Pilot 2 supply mode | `trade-6-supply.png` |
| Selected route | `seeded-match.png-flight-route.png` |
| Discovery | `seeded-match.png-discovery.png` |
| Special planet | `special-planets-ice-host.png` |
| Compact and wide | `seeded-match.png-1024.png`, `seeded-match.png-1600.png` |
| Pilot 2 | `six-player-hud.png` |

## Limitations and follow-up

The existing ASCII identity limit still applies. Long names shorten in the
strip and remain available on hover. Specialist views retain dense local
rows. Very small windows trade text size for keeping all controls reachable.
Future work could add larger scrollable action sheets, localized fonts,
keyboard navigation and higher-detail map sprites. The tests use SDL's dummy
video driver and real loopback sockets. A live desktop and separate physical
LAN machines remain useful for checking GPU rendering, DPI and usability.
