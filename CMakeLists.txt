cmake_minimum_required(VERSION 3.20)

project(MyGame
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Use the static MSVC runtime for Release, including SDL and all game libraries.
if(WIN32 AND MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>$<$<NOT:$<CONFIG:Release>>:DLL>")
endif()

# Keep SDL inside the project and build it with us.
if(ANDROID)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
else()
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
endif()

add_subdirectory(external/SDL EXCLUDE_FROM_ALL)

add_library(LanLobby src/LanLobby.cpp src/ReconnectToken.cpp src/RecoveryCheckpoint.cpp)
target_include_directories(LanLobby PUBLIC include)
if(WIN32)
    target_sources(LanLobby PRIVATE src/LanDiscoveryWindows.cpp)
    target_link_libraries(LanLobby PRIVATE ws2_32 iphlpapi dnsapi bcrypt advapi32)
elseif(IOS)
    target_sources(LanLobby PRIVATE src/LanDiscoveryIOS.cpp)
    target_compile_definitions(LanLobby PRIVATE STARFARERS_IOS)
    target_link_libraries(LanLobby PRIVATE "-framework Security" "-framework CoreFoundation")
elseif(APPLE)
    target_link_libraries(LanLobby PRIVATE "-framework Security" "-framework CoreFoundation")
else()
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    target_link_libraries(LanLobby PRIVATE OpenSSL::Crypto)
endif()

# The generated list is compiled into mobile builds. SDL reads the same relative
# names from the bundle or the Android asset manager without enumerating it.
file(GLOB packaged_boards CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "assets/boards/*.json")
set(board_manifest "")
foreach(path IN LISTS packaged_boards)
    string(APPEND board_manifest "    \"${path}\",\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/packaged_boards.inc" CONTENT "${board_manifest}")
set(game_assets ${packaged_boards} assets/sectors/starfarers_sector_catalog.json)
if(ANDROID)
    add_library(MyGame SHARED src/main.cpp)
    set_target_properties(MyGame PROPERTIES OUTPUT_NAME main)
    foreach(path IN LISTS game_assets)
        configure_file("${path}" "android-assets/${path}" COPYONLY)
    endforeach()
elseif(IOS)
    set(STARFARERS_BUNDLE_ID "org.example.Starfarers2D" CACHE STRING "Unique iOS app identifier")
    set(STARFARERS_TEAM "" CACHE STRING "Optional Apple development team ID")
    set(ios_assets ${game_assets} assets/fonts/OFL.txt external/json/LICENSE.MIT external/SDL/LICENSE.txt)
    add_executable(MyGame MACOSX_BUNDLE src/main.cpp ${ios_assets} ios/Assets.xcassets)
    target_link_libraries(MyGame PRIVATE "-framework CoreFoundation")
    set_source_files_properties(ios/Assets.xcassets PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    foreach(path IN LISTS ios_assets)
        get_filename_component(folder "${path}" DIRECTORY)
        set_source_files_properties("${path}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/${folder}")
    endforeach()
    # Static SDL3 supplies the platform frameworks (UIKit, Metal, etc.) transitively.
    set_target_properties(MyGame PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in"
        XCODE_ATTRIBUTE_GENERATE_INFOPLIST_FILE NO
        XCODE_GENERATE_SCHEME YES
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${STARFARERS_BUNDLE_ID}"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1"
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
        XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
    )
    if(STARFARERS_TEAM)
        set_property(TARGET MyGame PROPERTY XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${STARFARERS_TEAM}")
    endif()
else()
    add_executable(MyGame src/main.cpp)
endif()
# Embed the pre-baked OFL font. Running the game never requires Python or a font path.
set(atlas "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/barlow.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${atlas}")
file(READ "${atlas}" atlas_hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," atlas_bytes "${atlas_hex}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/barlow.inc" CONTENT "${atlas_bytes}")
add_library(MatchUI STATIC src/MatchUI.cpp src/SpaceArt.cpp)
target_include_directories(MatchUI PUBLIC include PRIVATE assets/fonts "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(MatchUI PUBLIC SDL3::SDL3)

add_library(GameUI STATIC
    src/Game.cpp src/GameAssets.cpp src/PointerInput.cpp src/GameHUD.cpp src/Menu.cpp
    src/BoardActions.cpp src/JoinPanel.cpp src/PartyMode.cpp
    src/GameOverPanel.cpp
    src/Button.cpp
    src/Slider.cpp
    src/SettingsPanel.cpp
    src/LobbyIdentityPanel.cpp
    src/MatchBoard.cpp
    src/BoardRenderer.cpp
    src/BoardNodePicker.cpp
    src/StartingColonyPanel.cpp
    src/TurnPanel.cpp src/PlayerTradePanel.cpp
    src/FlightPanel.cpp src/FriendshipPanel.cpp src/EncounterPanel.cpp
    src/BoardSelectionPanel.cpp
)

add_library(GameLogic src/GameRules.cpp src/Player.cpp src/StartingPlacement.cpp src/BoardState.cpp
    src/StartingColonyDraft.cpp src/StartingSetupActions.cpp src/HostResourceReserve.cpp
    src/MatchTurnController.cpp src/PlayerTradeRules.cpp src/MatchPlayerTrade.cpp
    src/TradeAndBuildRules.cpp src/TradeStationRules.cpp src/FriendshipCardRules.cpp
    src/MatchFriendship.cpp src/FlightRules.cpp src/MatchFlight.cpp
    src/LocalActionContext.cpp src/MatchStateObserver.cpp src/SpecialPlanets.cpp
    src/CombatRules.cpp src/EncounterRules.cpp src/MatchEncounter.cpp)
target_include_directories(GameLogic PUBLIC include)

target_include_directories(GameUI PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(MyGame PRIVATE GameUI)
target_link_libraries(GameUI PUBLIC MatchUI
    SDL3::SDL3
    LanLobby
    GameLogic
    BoardCore
)
set_property(TARGET MyGame PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

if(WIN32 AND MSVC AND NOT BUILD_SHARED_LIBS)
    add_custom_target(package_windows
        COMMAND "${CMAKE_COMMAND}" "-Dconfig=$<CONFIG>" "-Dgame=$<TARGET_FILE:MyGame>"
                "-Dassets=${game_assets};assets/fonts/OFL.txt"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PackageWindows.cmake"
        DEPENDS MyGame
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        VERBATIM
    )
endif()

# Helpful compiler warnings.
if(MSVC)
    target_compile_options(GameUI PRIVATE /W4 /permissive-)
    target_compile_options(GameLogic PRIVATE /W4 /permissive-)
    target_compile_options(LanLobby PRIVATE /W4 /permissive-)
    target_compile_options(MyGame PRIVATE
        /W4
        /permissive-
    )
else()
    target_compile_options(GameUI PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(GameLogic PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(LanLobby PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(MyGame PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
endif()

if(CMAKE_CROSSCOMPILING OR IOS OR ANDROID)
    set(BUILD_TESTING OFF)
    set(BUILD_BOARD_EDITOR OFF)
else()
    include(CTest)
endif()

# The reusable board library has no SDL or editor dependency.
add_library(BoardCore
    src/board/BoardTopology.cpp
    src/board/BoardValidator.cpp
    src/board/BoardSerializer.cpp
)
target_include_directories(BoardCore PUBLIC include)
target_include_directories(BoardCore SYSTEM PRIVATE external/json)
target_link_libraries(LanLobby PUBLIC BoardCore)
target_link_libraries(GameLogic PUBLIC BoardCore)
target_link_libraries(LanLobby PUBLIC GameLogic)

# Reusable catalog, deterministic setup, and bounded serialization; no SDL.
add_library(MatchSetup src/SectorCatalog.cpp src/MatchSetup.cpp src/MatchSetupSerializer.cpp src/DiscoveryState.cpp)
target_include_directories(MatchSetup PUBLIC include)
target_include_directories(MatchSetup SYSTEM PRIVATE external/json)
target_link_libraries(MatchSetup PUBLIC BoardCore)
target_link_libraries(GameLogic PUBLIC MatchSetup)
target_link_libraries(LanLobby PUBLIC MatchSetup)
if(MSVC)
    target_compile_options(MatchSetup PRIVATE /W4 /permissive-)
else()
    target_compile_options(MatchSetup PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(BUILD_BOARD_EDITOR "Build the standalone desktop hex board editor" ON)
if(BUILD_BOARD_EDITOR)
    add_library(BoardEditorImGui STATIC
        external/imgui/imgui.cpp
        external/imgui/imgui_draw.cpp
        external/imgui/imgui_tables.cpp
        external/imgui/imgui_widgets.cpp
        external/imgui/backends/imgui_impl_sdl3.cpp
        external/imgui/backends/imgui_impl_sdlrenderer3.cpp
        external/imgui/misc/cpp/imgui_stdlib.cpp
    )
    target_include_directories(BoardEditorImGui SYSTEM PUBLIC
        external/imgui external/imgui/backends external/imgui/misc/cpp)
    target_link_libraries(BoardEditorImGui PUBLIC SDL3::SDL3)
    add_executable(BoardEditor
        tools/BoardEditor/main.cpp
        tools/BoardEditor/EditorApp.cpp
        tools/BoardEditor/EditorCanvas.cpp
        tools/BoardEditor/EditorPanels.cpp
    )
    target_link_libraries(BoardEditor PRIVATE BoardCore BoardEditorImGui)
    set_property(TARGET BoardEditor PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

if(MSVC)
    target_compile_options(BoardCore PRIVATE /W4 /permissive-)
    if(BUILD_BOARD_EDITOR)
        target_compile_options(BoardEditor PRIVATE /W4 /permissive-)
    endif()
else()
    target_compile_options(BoardCore PRIVATE -Wall -Wextra -Wpedantic)
    if(BUILD_BOARD_EDITOR)
        target_compile_options(BoardEditor PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(BUILD_TESTING)
    # Run the bundle reader against a flat application resource root, from an unrelated cwd.
    add_executable(BundleAssetsTests tests/BundleAssetsTests.cpp src/GameAssets.cpp)
    target_compile_definitions(BundleAssetsTests PRIVATE STARFARERS_BUNDLE_TEST)
    target_include_directories(BundleAssetsTests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(BundleAssetsTests PRIVATE MatchSetup SDL3::SDL3)
    set_target_properties(BundleAssetsTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bundle/$<CONFIG>")
    foreach(path IN LISTS game_assets)
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundle/$<CONFIG>/${path}" INPUT "${CMAKE_CURRENT_SOURCE_DIR}/${path}")
    endforeach()
    add_test(NAME BundleAssetsTests COMMAND BundleAssetsTests)
    add_executable(MatchUITests tests/MatchUITests.cpp)
    target_link_libraries(MatchUITests PRIVATE GameUI)
    add_test(NAME MatchUITests COMMAND MatchUITests)
    add_executable(FullMatchTests tests/FullMatchTests.cpp)
    target_link_libraries(FullMatchTests PRIVATE GameLogic)
    foreach(scenario IN ITEMS Rotation Victory Authority Endurance)
        add_test(NAME FullMatch${scenario} COMMAND FullMatchTests "${CMAKE_CURRENT_SOURCE_DIR}/assets" ${scenario})
        set_tests_properties(FullMatch${scenario} PROPERTIES TIMEOUT 180 LABELS "full-match")
    endforeach()
    set_tests_properties(FullMatchEndurance PROPERTIES LABELS "full-match;endurance")
    add_executable(EncounterTests tests/EncounterTests.cpp)
    target_link_libraries(EncounterTests PRIVATE GameLogic)
    add_test(NAME EncounterTests COMMAND EncounterTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(FriendshipCardTests tests/FriendshipCardTests.cpp)
    target_link_libraries(FriendshipCardTests PRIVATE GameLogic)
    add_test(NAME FriendshipCardTests COMMAND FriendshipCardTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(TradeStationTests tests/TradeStationTests.cpp)
    target_link_libraries(TradeStationTests PRIVATE GameLogic)
    add_test(NAME TradeStationTests COMMAND TradeStationTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(SpecialPlanetTests tests/SpecialPlanetTests.cpp)
    target_link_libraries(SpecialPlanetTests PRIVATE GameLogic)
    add_test(NAME SpecialPlanetTests COMMAND SpecialPlanetTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(FlightTests tests/FlightTests.cpp)
    target_link_libraries(FlightTests PRIVATE GameLogic)
    add_test(NAME FlightTests COMMAND FlightTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(ShipConstructionTests tests/ShipConstructionTests.cpp)
    target_link_libraries(ShipConstructionTests PRIVATE GameLogic)
    add_test(NAME ShipConstructionTests COMMAND ShipConstructionTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(PlayerTradeTests tests/PlayerTradeTests.cpp)
    target_link_libraries(PlayerTradeTests PRIVATE GameLogic)
    add_test(NAME PlayerTradeTests COMMAND PlayerTradeTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(MatchTurnTests tests/MatchTurnTests.cpp)
    target_link_libraries(MatchTurnTests PRIVATE GameLogic)
    add_test(NAME MatchTurnTests COMMAND MatchTurnTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(StartingSetupTests tests/StartingSetupTests.cpp)
    target_link_libraries(StartingSetupTests PRIVATE GameLogic)
    add_test(NAME StartingSetupTests COMMAND StartingSetupTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json")
    add_executable(StartingColonyDraftTests tests/StartingColonyDraftTests.cpp)
    target_link_libraries(StartingColonyDraftTests PRIVATE GameLogic)
    add_test(NAME StartingColonyDraftTests COMMAND StartingColonyDraftTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json")
    add_executable(BoardNodePickerTests tests/BoardNodePickerTests.cpp src/BoardNodePicker.cpp src/BoardRenderer.cpp)
    target_link_libraries(BoardNodePickerTests PRIVATE MatchUI BoardCore MatchSetup SDL3::SDL3)
    add_test(NAME BoardNodePickerTests COMMAND BoardNodePickerTests)
    add_executable(StartingPlacementTests tests/StartingPlacementTests.cpp)
    target_link_libraries(StartingPlacementTests PRIVATE GameLogic)
    add_test(NAME StartingPlacementTests COMMAND StartingPlacementTests)
    add_executable(LanMatchProtocolTests tests/LanMatchProtocolTests.cpp)
    target_link_libraries(LanMatchProtocolTests PRIVATE LanLobby)
    if(WIN32)
        target_link_libraries(LanMatchProtocolTests PRIVATE ws2_32)
    endif()
    add_test(NAME LanMatchProtocolTests COMMAND LanMatchProtocolTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    # Includes full public-view recovery and malformed-snapshot validation in Debug.
    set_tests_properties(LanMatchProtocolTests PROPERTIES TIMEOUT 120)
    add_executable(MatchSetupTests tests/MatchSetupTests.cpp src/BoardRenderer.cpp)
    target_link_libraries(MatchSetupTests PRIVATE MatchUI MatchSetup SDL3::SDL3)
    target_include_directories(MatchSetupTests SYSTEM PRIVATE external/json)
    add_test(NAME MatchSetupTests COMMAND MatchSetupTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json" "${CMAKE_CURRENT_BINARY_DIR}/seeded-board.png")
    add_executable(SpecialPlanetIntegrationTests tests/SpecialPlanetIntegrationTests.cpp)
    target_link_libraries(SpecialPlanetIntegrationTests PRIVATE GameUI)
    add_test(NAME SpecialPlanetIntegrationTests COMMAND SpecialPlanetIntegrationTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json" "${CMAKE_CURRENT_BINARY_DIR}/special-planets")
    set_tests_properties(SpecialPlanetIntegrationTests PROPERTIES TIMEOUT 120)
    add_executable(TradeStationIntegrationTests tests/TradeStationIntegrationTests.cpp)
    target_link_libraries(TradeStationIntegrationTests PRIVATE GameUI)
    add_test(NAME TradeStationIntegrationTests COMMAND TradeStationIntegrationTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json" "${CMAKE_CURRENT_BINARY_DIR}/trade-stations")
    set_tests_properties(TradeStationIntegrationTests PROPERTIES TIMEOUT 120)
    add_executable(GameBoardIntegrationTests tests/GameBoardIntegrationTests.cpp)
    target_link_libraries(GameBoardIntegrationTests PRIVATE GameUI)
    add_test(NAME GameBoardIntegrationTests COMMAND GameBoardIntegrationTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards" "${CMAKE_CURRENT_BINARY_DIR}/seeded-match.png")
    # Headless SDL now also explores before founding; allow the bounded extra turns.
    set_tests_properties(GameBoardIntegrationTests PROPERTIES TIMEOUT 120)
    add_executable(MatchBoardTests tests/MatchBoardTests.cpp src/MatchBoard.cpp src/BoardRenderer.cpp)
    target_link_libraries(MatchBoardTests PRIVATE MatchUI BoardCore MatchSetup SDL3::SDL3)
    add_test(NAME MatchBoardTests COMMAND MatchBoardTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards")
    add_executable(BoardTests tests/BoardTests.cpp)
    target_link_libraries(BoardTests PRIVATE BoardCore)
    target_include_directories(BoardTests PRIVATE tools/BoardEditor)
    add_test(NAME BoardTests COMMAND BoardTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards")
    add_executable(PointerInputTests tests/PointerInputTests.cpp)
    target_link_libraries(PointerInputTests PRIVATE GameUI)
    add_test(NAME PointerInputTests COMMAND PointerInputTests)
    # Exercise desktop asset discovery from a nested executable directory
    # without assuming the build tree is inside the source tree.
    set(asset_fixture "${CMAKE_CURRENT_BINARY_DIR}/asset-fixture")
    foreach(path IN ITEMS assets/boards/classic.json assets/sectors/starfarers_sector_catalog.json)
        configure_file("${path}" "${asset_fixture}/${path}" COPYONLY)
    endforeach()
    add_executable(GameAssetsTests tests/GameAssetsTests.cpp)
    target_link_libraries(GameAssetsTests PRIVATE GameUI)
    set_target_properties(GameAssetsTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${asset_fixture}/build/$<CONFIG>")
    add_test(NAME GameAssetsTests COMMAND GameAssetsTests WORKING_DIRECTORY "$<TARGET_FILE_DIR:GameAssetsTests>")
    add_executable(ButtonTests tests/ButtonTests.cpp src/Button.cpp)
    target_include_directories(ButtonTests PRIVATE include)
    target_link_libraries(ButtonTests PRIVATE MatchUI SDL3::SDL3)
    add_test(NAME ButtonTests COMMAND ButtonTests)
    add_executable(MigrationTests tests/MigrationTests.cpp)
    target_link_libraries(MigrationTests PRIVATE LanLobby)
    add_test(NAME MigrationTests COMMAND MigrationTests)
    add_executable(ReconnectTests tests/ReconnectTests.cpp)
    target_link_libraries(ReconnectTests PRIVATE LanLobby)
    add_test(NAME ReconnectTests COMMAND ReconnectTests)
    set_tests_properties(ReconnectTests MigrationTests PROPERTIES TIMEOUT 90 LABELS "lan;full-match"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    add_executable(LanLobbyTests tests/LanLobbyTests.cpp)
    target_link_libraries(LanLobbyTests PRIVATE LanLobby)
    add_test(NAME LanLobbyTests COMMAND LanLobbyTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards")
    set_tests_properties(LanLobbyTests PROPERTIES TIMEOUT 120)
    set_tests_properties(LanLobbyTests LanMatchProtocolTests GameBoardIntegrationTests TradeStationIntegrationTests SpecialPlanetIntegrationTests
        PROPERTIES ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    add_executable(SettingsTests tests/SettingsTests.cpp src/Slider.cpp src/SettingsPanel.cpp src/Button.cpp)
    target_include_directories(SettingsTests PRIVATE include)
    target_link_libraries(SettingsTests PRIVATE MatchUI SDL3::SDL3 GameLogic)
    add_test(NAME SettingsTests COMMAND SettingsTests)
    add_executable(LobbyIdentityTests tests/LobbyIdentityTests.cpp src/LobbyIdentityPanel.cpp)
    target_include_directories(LobbyIdentityTests PRIVATE include)
    target_link_libraries(LobbyIdentityTests PRIVATE MatchUI SDL3::SDL3)
    add_test(NAME LobbyIdentityTests COMMAND LobbyIdentityTests)
    add_executable(FullMatchIntegrationTests tests/FullMatchIntegrationTests.cpp)
    target_link_libraries(FullMatchIntegrationTests PRIVATE GameUI)
    add_test(NAME DirectLAN COMMAND FullMatchIntegrationTests 2 "${CMAKE_CURRENT_BINARY_DIR}" direct)
    set_tests_properties(DirectLAN PROPERTIES TIMEOUT 180 LABELS "lan;sdl;touch;full-match"
        RESOURCE_LOCK playerPort2 WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    foreach(card IN ITEMS cargo storm)
        add_test(NAME EncounterLAN${card} COMMAND FullMatchIntegrationTests 2 "${CMAKE_CURRENT_BINARY_DIR}" ${card})
        set_tests_properties(EncounterLAN${card} PROPERTIES TIMEOUT 90 LABELS "lan;sdl;touch"
            RESOURCE_LOCK playerPort2 WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    endforeach()
    foreach(players IN ITEMS 2 6)
        add_test(NAME PartyLAN${players} COMMAND FullMatchIntegrationTests ${players} "${CMAKE_CURRENT_BINARY_DIR}" party)
        set_tests_properties(PartyLAN${players} PROPERTIES TIMEOUT 180 LABELS "lan;sdl;touch;full-match"
            RESOURCE_LOCK playerPort${players} WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
        add_test(NAME FullMatchLAN${players} COMMAND FullMatchIntegrationTests ${players} "${CMAKE_CURRENT_BINARY_DIR}")
        set_tests_properties(FullMatchLAN${players} PROPERTIES TIMEOUT 180 LABELS "lan;sdl;full-match"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    endforeach()
    foreach(players IN ITEMS 4 6)
        add_test(NAME BroadcastLAN${players} COMMAND FullMatchIntegrationTests ${players} "${CMAKE_CURRENT_BINARY_DIR}" broadcast)
        set_tests_properties(BroadcastLAN${players} PROPERTIES TIMEOUT 180 LABELS "lan;sdl;trade"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    endforeach()
    foreach(players RANGE 2 6)
        add_test(NAME StealLAN${players} COMMAND FullMatchIntegrationTests ${players} "${CMAKE_CURRENT_BINARY_DIR}" steal)
        set_tests_properties(StealLAN${players} PROPERTIES TIMEOUT 90 LABELS "lan;sdl;production"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            RESOURCE_LOCK playerPort${players}
            ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    endforeach()
    set_tests_properties(BroadcastLAN6 FullMatchLAN6 PROPERTIES RESOURCE_LOCK playerPort6)
    set_tests_properties(BroadcastLAN4 PROPERTIES RESOURCE_LOCK playerPort4)
    set_tests_properties(FullMatchLAN2 PROPERTIES RESOURCE_LOCK playerPort2)
    set_tests_properties(LanMatchProtocolTests LanLobbyTests PROPERTIES LABELS lan)
    set_tests_properties(GameBoardIntegrationTests TradeStationIntegrationTests SpecialPlanetIntegrationTests PROPERTIES LABELS "sdl;lan")
endif()
