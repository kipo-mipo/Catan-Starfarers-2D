# Gameplay and mobile foundations

## Start and join

Run `build/Debug/MyGame.exe` after a Debug build. Choose **Edit profile**, enter a name and tap or drag the color wheel. **Play LAN Multiplayer** calls the existing auto-host/join search. Check the host and local labels in the lobby. Identity remains editable before match start. The host can cycle or refresh layouts, check placement validity, scroll through Match Settings and start once the plan is valid. Leave Lobby returns to the menu. A failed connection displays the transport diagnostic and allows another attempt.

[Menu.cpp](../src/Menu.cpp) draws the layered starfield, planets, original freighter, status and six slots. It uses the embedded Barlow atlas, renderer-owned sky texture, cached planet meshes and a local animation clock. The same lobby, identity, settings and board panels own the controls. The synchronized roster supplies colors and IDs. The client sees the host's chosen board, placement mode, rounds, victory target, equipment and resource counts. There is no additional ready state.

## Encounters

1. Review the introduction and choose the desired branch. For Tethered Cargo, salvage leads to a result and then a board prompt.
2. Select a cyan ship. A shared intersection opens a short list of owner, type and secondary ID buttons. A highlighted ship alone never commits a decision. Check the gold outline, current speed, ship type and prompt. Pan, zoom or fit the map before confirming. Escape clears the selection.
3. Confirm at the ship. The outcome appears through the existing encounter presentation. Other players wait with the board visible.

[EncounterPanel](../src/EncounterPanel.cpp) gets candidates from `encounterChoices`, picks the projected node and keeps a separate tentative selection. Flight planning is inactive during encounters. The button follows the current camera and disappears outside the viewport. Game reset and revision changes discard stale choices and presses. The existing typed request carries the encounter identity, decision step and selected value inside the normal revision-checked envelope.

Equipment decisions use the actor's physical inventory and `equipmentCaps`. The full row is a selection target when the host offers that type. The capacity bar shows the current count. The projected count and named confirmation preview the one-unit change. Scientist bonuses stay separate. Empty lists, combat and result continuations use the existing automatic path. The global participant order is unchanged.

## Flight and multiplayer

[MatchFlight](../src/MatchFlight.cpp) combines the ordinary finish rejection with a search for a remaining action. It checks founding before movement on each owned ship. Movement uses the same public sectors, remaining speed, eligibility and first reachable endpoint search as route previews. No endpoint can override a rejected finish. This preserves discovery interruptions, No Blockade, opposing launch sites and prior colony-site obligations. A legal colony is always optional. The host never chooses a ship, establishes a colony, moves a piece or ends Trade & Build for the player.

[LanLobby](../src/LanLobby.cpp) caches the automatic request, including an empty result, by match and draft revision. Only a live host can commit it. The timer resets on a changed revision. A manual pass supersedes the old opportunity. There is at most one automatic commit per tick, with independent Pilot 1 and Pilot 2 opportunities. The normal transactional discovery-aware validation still runs at commit.

An exhausted opportunity waits 1.15 seconds, or 2.6 seconds immediately after a shake. Automatic encounter results retain their 3.2-second interval. A roll after an automatic final finish waits 1.1 seconds for the HUD notice. The usual roll and shake delay is 0.25 seconds. The observation is cosmetic and requires no acknowledgment. As with other effects, a delayed snapshot can skip a presentation.

**CSF23 remains unchanged.** Both manual and automatic passes produce the same legitimate transition. The HUD reports the observed pilot finishing in either case. An older host still requires a manual pass, so the control remains available. An older client should be able to consume the normal committed snapshot. Stale manual requests still encounter the same match, sender, revision and action ID checks. Mixed-build sessions remain untested.

## Touch and compact view

Run `build/Debug/MyGame.exe --mobile-preview` to open a 900 by 480 desktop window using the touch HUD. The mouse is still available. For simulated finger input use the tests below.

- Tap a piece or site, then tap the separate confirmation. Tap an empty area to clear an ordinary selection. Drag one finger to pan. Pinch with two fingers to zoom about their moving midpoint. Middle drag, wheel and Escape remain available.
- Tap player panels, pieces, resources and visible planets to inspect them. Resource supply is also shown on compact cards. Tap the hand to start trading. Tap either composer row to add and use its minus area to subtract. Supply trades and broadcast offers, counters, responses and final confirmation use the same controls and host validation.
- Open **Menu** for History, Friendship and Report in compact play. Drag a list to scroll. Oversized dialogs scroll the body while keeping the header and hand visible. History has independent private and public lists.

[PointerInput](../src/PointerInput.cpp) receives logical coordinates after SDL conversion. It records the starting surface and withholds the tap until release. Nine logical units separate a tap from a drag. A second contact suppresses taps until the gesture ends. The dispatcher sends resolved taps through existing button press and release handlers. Camera gestures transform the map directly. List drags produce scroll steps instead of board input. Touch-generated mouse events and mouse-generated finger events are filtered.

[MatchLayout](../include/MatchLayout.hpp) uses output pixels, display scale and the window safe area. The compact canvas has a 780 by 480 minimum, smaller roster, 46-unit toolbar and confirmation targets, and a 78-unit hand. Scroll offset is applied in opposite directions for rendering and hit testing. Very small displays can still scale targets below 44 physical display units. Menu and game-over screens retain a fitted 1280 by 720 coordinate system. Portrait prioritizes fitting the complete interface. See the [device roadmap](mobile-integration-roadmap.md) for limitations.

## Reproduce verification

From the repository root with an existing Visual Studio build directory, run

```powershell
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug -j5 --output-on-failure
git diff --check
```

The SDL fixtures use dummy video and software rendering. FullMatchLAN2 and FullMatchLAN6 use TCP and UDP loopback. EncounterLANcargo and EncounterLANstorm use seeded remote respondents. PointerInputTests covers tap, drag, pinch, cancellation, synthetic events and compact dimensions. GameAssetsTests runs from a nested executable directory and loads the board and sector catalog without changing the working directory. The desktop captures are generated locally in `build/`.

| View | PNG file |
| --- | --- |
| Main menu | seeded-match.png-menu.png |
| Profile | seeded-match.png-profile.png |
| Two and six players | seeded-match.png-lobby.png, lobby-six.png |
| Settings | seeded-match.png-settings.png, seeded-match.png-settings-scrolled.png |
| Ship selection and confirmation | encounter-board.png, encounter-anchored.png |
| Physical loss | equipment-loss.png |
| Automatic pass | flight-complete.png |
| Landscape and trade | mobile-board.png, mobile-trade.png |
| Equipment dialog and scroll | mobile-encounter.png, mobile-encounter-scrolled.png |

These captures verify desktop rendering and simulated input. Android and iOS compilation, real device ergonomics, background networking and cross-device LAN behavior remain unverified.
