# Run Starfarers 2D on an iPhone

This is a foreground LAN client for development. Windows hosts the match. The iPhone uses the same C++20 game, SDL3 renderer, CSF23 messages and private hands. The first Apple build, signature, installation and physical LAN session still need verification on a Mac and iPhone.

## 1. Prepare the Mac and sources

Install full Xcode from the Mac App Store. Open it once, accept its license and install iOS platform support and an iPhone simulator runtime. Use an Xcode version that supports the phone's iOS version. Install [CMake](https://cmake.org/download/) 3.28 or newer, or run `brew install cmake` if Homebrew is installed. From Terminal, check the selected tools.

```sh
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
xcodebuild -version
xcrun --sdk iphoneos --show-sdk-version
xcrun --sdk iphonesimulator --show-sdk-version
cmake --version
```

If using the supplied `Starfarers-iOS-source.zip`, unzip it, enter the folder containing `CMakePresets.json` and skip to step 2. The snapshot includes SDL and has no Git history. Otherwise, once these changes are on GitHub, clone the revision that contains them.

```sh
git clone --recurse-submodules https://github.com/kipo-mipo/Catan-Starfarers-2D.git
cd Catan-Starfarers-2D
git submodule update --init --recursive
```

The original checkout at `06c43a4` has SDL in a separate repository. The other game dependencies are tracked. For a fresh clone or snapshot without SDL, fetch the exact SDL 3.5.0 development revision used on Windows.

```sh
if [ ! -e external/SDL ]; then
    git clone https://github.com/libsdl-org/SDL.git external/SDL
    git -C external/SDL checkout --detach 6dc2b2c866ee926bed6cfda891dcdee62dd81bc4
fi
git -C external/SDL rev-parse HEAD
test -f external/SDL/CMakeLists.txt && test -f ios/Info.plist.in
```

If SDL already exists, check the revision and preserve local changes before switching it. Use a clean separate checkout for a reproducible test.

## 2. Generate the device project

Replace the example identifier with a unique reverse-domain identifier for your account. Reuse it on subsequent builds. The presets use separate build directories under `build/`.

```sh
export BUNDLE_ID=org.example.replaceThisWithYourName.Starfarers2D
cmake --preset ios-device -DSTARFARERS_BUNDLE_ID="$BUNDLE_ID"
open build/ios-device/MyGame.xcodeproj
```

The `MyGame` scheme builds a landscape iPhone application for arm64 with a default deployment target of iOS 16.0. Pass `-DCMAKE_OSX_DEPLOYMENT_TARGET=17.0` if your SDK requires a higher minimum and your phone supports it. CMake builds SDL statically with its Apple framework dependencies. The [SDL iOS guide](../external/SDL/docs/README-ios.md) describes the header-only entry point already included by `src/main.cpp`. There is no second main function, Swift target, separate SDL framework installation, BoardEditor or desktop test suite in the app.

## 3. Sign, install and launch

1. In Xcode settings, add your Apple Account under Accounts. A free Personal Team can install a development build on your own phone.
2. Select the **MyGame** project, then the **MyGame** app target. In **Signing & Capabilities**, keep **Automatically manage signing** checked, choose your team and confirm the unique bundle identifier. To keep the team through regeneration, add `-DSTARFARERS_TEAM=YOUR_TEAM_ID` to the CMake command locally. Keep credentials, profiles and keys out of Git.
3. Connect the unlocked phone by cable, trust the Mac and let Xcode pair and prepare it. Select that phone as the run destination. Enable **Settings → Privacy & Security → Developer Mode** on the phone, restart and confirm. Pairing can be required before the switch appears. See [Apple's Developer Mode guide](https://developer.apple.com/documentation/xcode/enabling-developer-mode-on-a-device).
4. Choose **Product → Run** (Command-R) for MyGame. Allow Xcode to register the device and provision the build. If iOS requests trust for the developer, review the matching account in **Settings → General → VPN & Device Management**. Run again. Look for the menu and the Xcode console message confirming board and catalog loading. Later you can launch **Starfarers 2D** from the Home Screen.
5. [Personal Team limits](https://developer.apple.com/help/account/basics/about-your-developer-account) include seven-day provisioning, up to ten App IDs and three devices, and up to three installed development apps per device. Rebuild and install again after expiry. No paid membership or special networking entitlement is needed for the direct TCP prototype.

For a compile-only device check without provisioning, run the following. This build cannot be installed unsigned.

```sh
cmake --build build/ios-device --config Debug --target MyGame -- CODE_SIGNING_ALLOWED=NO
```

## 4. Check the simulator and resources

```sh
cmake --preset ios-simulator -DSTARFARERS_BUNDLE_ID="$BUNDLE_ID"
cmake --build build/ios-simulator --config Debug --target MyGame -- CODE_SIGNING_ALLOWED=NO
APP="$(find build/ios-simulator -type d -name MyGame.app -print -quit)"
plutil -lint "$APP/Info.plist"
plutil -p "$APP/Info.plist"
test -f "$APP/Assets.car"
for f in assets/boards/*.json assets/sectors/starfarers_sector_catalog.json assets/fonts/OFL.txt external/SDL/LICENSE.txt external/json/LICENSE.MIT; do
    cmp "$f" "$APP/$f" || exit 1
done
open build/ios-simulator/MyGame.xcodeproj
```

Select a compatible iPhone simulator and run MyGame. The simulator preset uses the default Xcode architecture. On Apple silicon you can explicitly add `-DCMAKE_OSX_ARCHITECTURES=arm64` to that preset command. Check both landscape rotations, the safe edges, menu, profile and keyboard. Use a physical iPhone to verify network privacy and real multitouch.

[CMake's iOS bundle layout](https://cmake.org/cmake/help/latest/prop_sf/MACOSX_PACKAGE_LOCATION.html) strips the leading `Resources/` component. SDL's `SDL_GetBasePath()` supplies the bundle resource directory. At launch the iPhone parses every board in the generated manifest and the catalog through read-only SDL streams. The Barlow atlas is embedded in the executable and the game draws its remaining artwork procedurally. The app icon is compiled from `ios/Assets.xcassets`. The host sends the actual selected board. The client never needs the host's filesystem. Desktop custom board discovery is unchanged.

## 5. Join Windows

1. On Windows, build the same revision with `cmake -S . -B build` and `cmake --build build --config Release --target MyGame --parallel 6`. Launch `build\Release\MyGame.exe`. If prompted, allow the game on your trusted private network.
2. Select **Host LAN Game**. Read the **CSF23** IPv4 address and TCP port in the lobby. **Next IP** cycles through active IPv4 addresses when there are multiple adapters. Choose the Ethernet or Wi-Fi adapter on the phone's LAN. **Copy Address** copies `address:port`. The port can change each time. UDP 45873 is the desktop discovery port.
3. Put the phone on the same local network. Edit the name and piece color. Select **Join LAN Game**, type the IPv4 and port separately, dismiss the decimal pad with **Done**, then tap **Connect**. The phone makes its first LAN request here. Allow local network access when prompted. A first attempt can fail before the prompt is answered. Tap **Retry** with the same values. **Back** cancels a pending join.
4. If it fails, check **Settings → Privacy & Security → Local Network → Starfarers 2D**. Also check the current endpoint, Windows firewall, Wi-Fi client isolation, VPN routing, available seats and matching protocol. A failed socket alone cannot distinguish denial from these other causes. No port forwarding is needed.
5. Confirm both players appear, then choose the board and settings on Windows and start. To leave, use **Leave Lobby** in the lobby or match menu. Leaving an active match ends it for the group. Rejoin from the menu once the host has a lobby again.

For a local rehearsal, launch a second Windows instance with `build\Release\MyGame.exe --mobile-preview` and enter `127.0.0.1` with the displayed port. A phone must use the Windows LAN address. Normal desktop **Play LAN Multiplayer** retains UDP discovery. The iOS target disables discovery and hosting. It declares `NSLocalNetworkUsageDescription` and uses unicast TCP. Future discovery could use [Apple-approved multicast access](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.developer.networking.multicast) for the broadcast protocol, or specific Bonjour services advertised by a compatible Windows host. Neither is enabled. See [Apple TN3179](https://developer.apple.com/documentation/technotes/tn3179-understanding-local-network-privacy).

### If the iPhone does not show a Local Network alert

Run on the phone from Xcode. Filter the console for `[LAN]`. At startup the game checks the main bundle for a nonempty `NSLocalNetworkUsageDescription` string. For an independent check, use **Products → MyGame.app → Show in Finder** and substitute the path to that device build below.

```sh
plutil -extract NSLocalNetworkUsageDescription raw -o - "/path/to/MyGame.app/Info.plist"
```

If missing, regenerate with the device preset and check that the target uses the project's plist template. Run the rebuilt app. The privacy key supplies explanatory text. An eligible network operation triggers the alert.

1. On Windows run `ipconfig`. Match **Next IP** to the physical Wi-Fi or Ethernet adapter on the phone's network. Avoid loopback, virtual switches and VPN addresses. A routed destination may never trigger local privacy. Compare the phone's Wi-Fi address and subnet mask with the chosen destination.
2. Tap **Connect** in the foreground. Look for the tap, validated destination, iOS UDP probe and TCP connect result in that order. Validation failures stop before any socket opens. The probe only connects a UDP socket to the entered address, sends no data and requires no UDP listener. Its selected source can help identify the route. Neither success nor failure is a permission verdict.
3. A pending TCP connect is normal. The client polls without blocking for up to 15 seconds. For an initial access or route error it schedules one fresh TCP attempt after 1.5 seconds of wall time, processed when foreground updates resume. If it still fails, check Settings, confirm the current host port and tap **Retry**. **Back** cancels the attempt. A prior decision can prevent another alert. See [Apple TN3179](https://developer.apple.com/documentation/technotes/tn3179-understanding-local-network-privacy).
4. **TCP connected** means the socket reached a listener. If the next step fails, check the host's CSF23 version, lobby capacity and whether a match already started. The first snapshot has a five-second idle limit within the original 15-second connection deadline. Capture the stage, numeric error, iOS version and host logs for diagnosis. Redact network addresses before sharing logs publicly.

## 6. Update and retest

In a Git clone, pull the game changes and regenerate the project. For a source snapshot, extract the newer snapshot into a fresh directory and repeat setup instead. Check for a changed SDL pin. Rerun CMake after changing maps, presets, bundle settings or dependencies.

```sh
git pull --ff-only
git submodule update --init --recursive
cmake --preset ios-device -DSTARFARERS_BUNDLE_ID="$BUNDLE_ID"
open build/ios-device/MyGame.xcodeproj
```

Select the same team and phone, then Command-R. Xcode project edits may be replaced during regeneration. On Windows, `cmake --build build --config Release --parallel 6` followed by `ctest --test-dir build -C Release --output-on-failure -j 3` runs the desktop suite. `DirectLAN` exercises a loopback join through the compact UI followed by a seeded match. `BundleAssetsTests` simulates the resource root on desktop. Neither verifies an Apple build.

## Physical-device acceptance record

Record the phone model, iOS and Xcode versions, game and SDL revisions, Windows version, network type, date and tester. For each issue, include the step, expected and actual behavior, orientation, match phase and relevant Xcode console and host logs. Redact account and signing details. Leave checks open until performed on the phone.

- [ ] Install and cold-launch. Check icon, menu, font, animations and console resource path.
- [ ] Rotate both ways. Check camera cutout, home indicator, card labels, six-player HUD and readable popups.
- [ ] Edit name and color, dismiss the keyboard and verify both on the host.
- [ ] Verify first-use prompt, denial, Settings recovery and retry. Test a wrong port and Back. No second lobby should appear.
- [ ] Join the Windows host, verify both rosters, leave and rejoin. Confirm board and settings, then start.
- [ ] Tap colony and ship sites, confirm the chosen type, drag and pinch near confirmations without submitting. Inspect a planet and player.
- [ ] Check planet motion, pan, pinch, Fit Board, automatic rolls, shakes and Flight completion.
- [ ] Add and subtract cards, trade with supply and broadcast trades in both directions. Compare the correct private hands and counts after each action.
- [ ] Scroll popups, pick an encounter ship, resolve decisions, move, found a colony, build a Trade Station and inspect the board during Friendship Card selection.
- [ ] Finish a complete match, compare final scores and leave.
- [ ] During a separate session, interrupt a pending tap with screen lock, an incoming call and backgrounding. Check resume, keyboard dismissal, rendering and no delayed action. Drop Wi-Fi and test a long suspension. Expect the normal timeout and match-ending disconnect policy. There is no background hosting or automatic match recovery.
