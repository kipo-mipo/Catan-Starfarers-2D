# Android and iOS integration roadmap

## What runs today

Windows desktop uses C++20, CMake, the bundled SDL 3.5.0 headers and the same game and LAN controllers as before. The desktop `--mobile-preview` flag selects the compact match layout. See [milestone 4](ui-mobile-milestone-4.md) for commands, captures and gesture tests. No Android or iOS binary has been compiled or run for this milestone. The mobile branches below are scaffolding. The Windows environment had no detected Android SDK or NDK.

## Build and resources

- Use separate CMake build trees. Cross builds exclude CTest executables and BoardEditor. Desktop developers can use `-DBUILD_BOARD_EDITOR=OFF -DBUILD_TESTING=OFF` independently. GameUI links MatchUI, GameLogic, BoardCore and LanLobby. MatchSetup and the rules still compile without SDL.
- **Android** needs the SDK, NDK CMake toolchain, JDK, Gradle project and SDLActivity Java glue matching the bundled SDL. Build the MyGame shared target with output name `main`, package both `libmain.so` and shared SDL3 for each ABI, and include the generated `android-assets` directory as a Gradle assets source root. It contains the relative `assets/boards` and `assets/sectors` paths used by SDL. Verify the C++ runtime choice, supported API levels, landscape orientation, insets and activity lifecycle on device. See [the bundled Android guide](../external/SDL/docs/README-android.md).
- **iOS** needs macOS, Xcode, an iOS toolchain, deployment target, bundle identifier, Info.plist, entitlements, provisioning and signing. The CMake bundle target places the JSON files under Resources with their relative folders. Check the actual resource root returned by SDL and configure supported landscape orientations. Verify SDL entry-point behavior on simulator and device. See [the bundled iOS guide](../external/SDL/docs/README-ios.md).
- [GameAssets](../src/GameAssets.cpp) uses bounded SDL IO reads and the existing JSON parsers. Desktop uses the project asset folder when present, then checks beside the executable and its parents without changing process working directory. It enumerates custom boards on refresh. Mobile builds compile a CMake-generated list of packaged board names. Reconfigure and repackage after adding maps. The font atlas remains embedded. Only the host loads the catalog. LanLobby receives a reader function and has no SDL dependency.
- Treat packaged assets as read-only. The optional preference directory helper uses SDL_GetPrefPath. Future imported boards or settings should use a separate writable path and the same validation. No save files, import system or storage permission are required by the current game.

## Input, display and lifecycle

SDL converts both window and normalized finger events into renderer coordinates. The safe rectangle is measured in window units, converted to output pixels and used to fit the canvas. Renderer scale and viewport offset apply in both directions. Test notches, rounded corners, navigation bars, multi-window resizing, rotation, density changes, physical tap accuracy and simultaneous fingers. Check the compact roster with six players. Portrait uses a fitted landscape composition and can leave substantial blank space. Profile, settings, lobby and final scores still scale from desktop coordinates. Tune those on real hardware and verify actual physical target sizes.

Name entry retains the 24-printable-ASCII wire limit and fallback name. SDL starts and stops text input on focus changes. The field is near the top and reports its window rectangle and caret offset to SDL on focus, edits and layout changes. Test keyboard insets, OS Back, Return, dismissal and interruption with real IMEs. Unicode support would require coordinated validation, text editing, font and protocol work.

SDL may deliver lifecycle notifications only to an event watcher. The watcher in Game sets atomic flags. The main thread cancels held input and pending gestures, discards queued pointer events across suspension, pauses rendering and lobby updates in the background, and resumes with a zero first delta. Normal frame time is bounded to 250 ms. Focus loss cancels input without suspending desktop networking. Renderer device reset rebuilds the atlas and sky. There are no persistent render targets. Unrecoverable device loss stops the loop. Termination is best effort because an OS can end the process before cleanup.

Treat LAN play as foreground-only. On resume, process the actual transport state. Existing heartbeat timeouts and peer departure rules still apply. Losing a player ends the active match and losing the host clears the session. Do not replay missed ticks, migrate hosts or assume a suspended socket can resume the match. Test short interruptions and forced termination on both sides. [Android Doze and App Standby](https://developer.android.com/training/monitoring-device-state/doze-standby) can defer networking. [Apple's background execution guidance](https://developer.apple.com/documentation/uikit/extending-your-app-s-background-execution-time) describes limited time before suspension.

## LAN permission and device checklist

The current discovery protocol sends IPv4 UDP broadcast and loopback queries on port 45873. Offers advertise a TCP listener port. The host remains the sole authority. CSF23 payloads, recipient-specific hands and the public discovery view are unchanged. Do not start discovery until the required platform permission is available. Explain denial, allow retry and preserve an offline menu. Permission requests and platform configuration still need native integration.

### Android

Declare `android.permission.INTERNET` for sockets. Include `ACCESS_NETWORK_STATE` if monitoring connection state. [Android networking setup](https://developer.android.com/develop/connectivity/network-ops/connecting) covers these install-time permissions. On Android 17 for target SDK 37 or higher, declare and request `android.permission.ACCESS_LOCAL_NETWORK` at runtime for this direct TCP and UDP flow. Android 16's opt-in test path uses `NEARBY_WIFI_DEVICES`. Verify against the selected target SDK using [Android local network permission guidance](https://developer.android.com/privacy-and-security/local-network-permission).

Test UDP reception on several Wi-Fi chipsets, routers and guest networks. Broadcast filtering and AP isolation can prevent discovery. The current protocol uses broadcast. If a future multicast implementation requires a [Wi-Fi multicast lock](https://developer.android.com/reference/android/net/wifi/WifiManager.MulticastLock), evaluate [CHANGE_WIFI_MULTICAST_STATE](https://developer.android.com/reference/android/Manifest.permission#CHANGE_WIFI_MULTICAST_STATE), scope the lock to active discovery and release it promptly. A lock cannot grant local network permission.

### iOS

Provide `NSLocalNetworkUsageDescription` explaining that the game finds nearby players and connects over Wi-Fi. For this custom UDP broadcast protocol request and provision the `com.apple.developer.networking.multicast` entitlement. Declare `NSBonjourServices` only if browsing or registering Bonjour services is introduced. Exercise first-use prompts in the foreground. A socket operation can fail before the user has answered. Retry after authorization and respect denial. [Apple TN3179](https://developer.apple.com/documentation/technotes/tn3179-understanding-local-network-privacy) covers broadcast, TCP and local privacy requirements.

### Acceptance on devices

Verify nonblocking connect and accept, address sizes, partial sends, timeout behavior, `MSG_NOSIGNAL` or `SO_NOSIGPIPE` and network interface changes on each POSIX target. Test an IPv4-capable local network with desktop and phone as alternating hosts. Test denial, revoked permission, restricted broadcast, two and six players, simultaneous launch, disconnect, restart and loss of Wi-Fi. Compare public revisions and each recipient's private hand. Loopback success on Windows cannot establish any of these device results.
