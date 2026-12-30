cmake_minimum_required(VERSION 3.21)

project(RevenantFix LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(RevenantFix SHARED
  src/core.cpp
  src/ui_dispatch_guard.cpp
  src/session_guards.cpp
  src/log.cpp
  src/transport_diag.cpp
  src/abyss_transport.cpp
  src/pair_relink.cpp
  src/session_loss_trace.cpp
  src/stale_match.cpp
  src/expedition_solo.cpp
  src/buddy_fix.cpp
  src/reward_fix.cpp
  src/reconnect_fix.cpp
  src/network_tools.cpp
  src/peer_session/PeerSessionRuntime.cpp
  src/dllmain.cpp
  src/lan_party.cpp
  src/steam_lan_route.cpp
  src/reconnect_maintenance.cpp
  src/menu_status_calc.cpp
  src/six_player_ui.cpp
  src/rejoin_number.cpp
  src/coop_guard.cpp
)
set_source_files_properties(src/pair_relink.cpp src/coop_guard.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(src/steam_lan_route.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

set_target_properties(RevenantFix PROPERTIES
  UNITY_BUILD ON
  UNITY_BUILD_MODE BATCH
  UNITY_BUILD_BATCH_SIZE 16
)

target_compile_definitions(RevenantFix PRIVATE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
)

if(MSVC)
  target_compile_options(RevenantFix PRIVATE /utf-8 /W4 /EHsc /permissive- /Gy /Gw)
  target_link_options(RevenantFix PRIVATE /OPT:REF /OPT:ICF)
endif()

target_link_libraries(RevenantFix PRIVATE advapi32)

add_executable(LanPartyProtocolTests tests/lan_protocol_tests.cpp)

# Single local contract for the already-shared effect-application entry.
target_include_directories(RevenantFix PRIVATE "${CMAKE_CURRENT_LIST_DIR}/include")

# Test build: opens the round-table room by itself once (one-PC check of the lan.party.open native path).
option(ELDENNR_ROOM_OPEN_TEST "Open the room at the round table without a launcher ask" OFF)
if(ELDENNR_ROOM_OPEN_TEST)
  target_compile_definitions(RevenantFix PRIVATE ELDENNR_ROOM_OPEN_TEST=1)
endif()
option(ELDENNR_BUILD_REWARD_TESTS "Build in-process reward and effect interop fixtures" ON)
if(ELDENNR_BUILD_REWARD_TESTS)
  get_target_property(rf_sources RevenantFix SOURCES)
  add_executable(RewardInteropTests tests/reward_interop_tests.cpp ${rf_sources})
  set_target_properties(RewardInteropTests PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 16)
  target_include_directories(RewardInteropTests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/include")
  target_compile_definitions(RewardInteropTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(RewardInteropTests PRIVATE /utf-8 /W4 /EHsc /permissive- /Gy /Gw)
  target_link_options(RewardInteropTests PRIVATE /OPT:REF /OPT:ICF)
  target_link_libraries(RewardInteropTests PRIVATE advapi32)
  add_executable(SuccessorStatusTests tests/successor_status_tests.cpp ${rf_sources})
  set_target_properties(SuccessorStatusTests PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 16)
  target_include_directories(SuccessorStatusTests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/include")
  target_compile_definitions(SuccessorStatusTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(SuccessorStatusTests PRIVATE /utf-8 /W4 /EHsc /permissive- /Gy /Gw)
  target_link_libraries(SuccessorStatusTests PRIVATE advapi32)
  add_library(CoreEffectFixture SHARED tests/core_effect_fixture.cpp)
  set_target_properties(CoreEffectFixture PROPERTIES OUTPUT_NAME NightreignRoguelikeCore RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/fixture-modules")
endif()
option(ELDENNR_BUILD_RECONNECT_MAINTENANCE_TESTS "Build offline reconnect/logging regression tests" ON)
if(ELDENNR_BUILD_RECONNECT_MAINTENANCE_TESTS)
  get_target_property(rf_sources RevenantFix SOURCES)
  add_executable(ReconnectMaintenanceTests tests/reconnect_maintenance_tests.cpp ${rf_sources})
  set_target_properties(ReconnectMaintenanceTests PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 16)
  target_include_directories(ReconnectMaintenanceTests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/include")
  target_compile_definitions(ReconnectMaintenanceTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX ELDENNR_RF_MAINTENANCE_TESTING)
  target_compile_options(ReconnectMaintenanceTests PRIVATE /utf-8 /W4 /EHsc /permissive- /Gy /Gw)
  target_link_libraries(ReconnectMaintenanceTests PRIVATE advapi32)
endif()

add_executable(WorldReadinessTests tests/world_readiness_tests.cpp)
add_executable(SteamLanRouteTests tests/steam_lan_route_tests.cpp)
target_compile_options(SteamLanRouteTests PRIVATE /utf-8 /W4 /EHsc)

# Session recovery is compiled into RevenantFix, never a second shipping DLL.
set_source_files_properties(src/peer_session/PeerSessionRuntime.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
add_executable(PeerSessionTests src/peer_session/PeerSessionTests.cpp src/peer_session/PeerSessionRuntime.cpp)
target_compile_definitions(PeerSessionTests PRIVATE PEER_SESSION_FIXTURE=1 WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(PeerSessionTests PRIVATE /utf-8 /W4 /EHsc /guard:cf)
target_link_options(PeerSessionTests PRIVATE /guard:cf)
enable_testing()
if(TARGET ReconnectMaintenanceTests)
  foreach(mode on off unset invalid prefix)
    add_test(NAME CoopGuard-${mode} COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --coop-guard ${mode})
  endforeach()
  add_test(NAME ExpeditionSolo COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --expedition-solo)
  add_test(NAME ExpeditionSoloLog COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --expedition-solo-log)
  add_test(NAME ExpeditionSoloLoggingOff COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --solo-logging-off)
  add_test(NAME ExpeditionSoloTestLoggingOff COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --solo-test-logging-off)
  add_test(NAME ExpeditionSoloRotation COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --solo-rotation)
  add_test(NAME NativePairRelink COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --pair-relink)
  set(ELDENNR_GAME_EXE "" CACHE FILEPATH "Mapped, never started")
  if(EXISTS "${ELDENNR_GAME_EXE}")
    add_test(NAME RejoinNumber COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --rejoin-number "${ELDENNR_GAME_EXE}")
  endif()
  add_test(NAME SessionLossTrace COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --session-loss)
  add_test(NAME StaleMatch COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --stale-match)
  add_test(NAME ReconnectRestoreRetry
    COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --restore-retry)
  add_test(NAME ReconnectTitleReturnRecords
    COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --title-return)
  add_test(NAME ReconnectTransportDiagnostics
    COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}" --transport-diag)
endif()
add_test(NAME EmbeddedPeerPolicyAndRuntime COMMAND PeerSessionTests)
add_test(NAME SteamLanRoute COMMAND SteamLanRouteTests)
add_test(NAME EmbeddedPeerNegativeControl COMMAND PeerSessionTests --negative-control)
add_executable(PeerSessionHostTests src/peer_session/PeerSessionHostTests.cpp src/peer_session/PeerSessionRuntime.cpp)
target_compile_definitions(PeerSessionHostTests PRIVATE PEER_SESSION_FIXTURE=1 WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(PeerSessionHostTests PRIVATE /utf-8 /W4 /EHsc /guard:cf)
target_link_options(PeerSessionHostTests PRIVATE /guard:cf)
add_test(NAME EmbeddedHostLifecycle COMMAND PeerSessionHostTests)
add_executable(LaneRepairTests src/peer_session/LaneRepairTests.cpp)
target_compile_options(LaneRepairTests PRIVATE /utf-8 /W4 /EHsc)
add_test(NAME EmbeddedLaneRepair COMMAND LaneRepairTests)



# Exact-build interaction guard and formal startup retry regression fixtures.
add_library(NrUiMinHook STATIC
  ../common/minhook/src/buffer.c ../common/minhook/src/hook.c
  ../common/minhook/src/trampoline.c ../common/minhook/src/hde/hde64.c)
target_include_directories(NrUiMinHook PUBLIC ../common/minhook/include)
target_compile_definitions(NrUiMinHook PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
get_target_property(interaction_sources RevenantFix SOURCES)
add_executable(StartupRetryTests tests/StartupRetryTests.cpp ${interaction_sources})
set_target_properties(StartupRetryTests PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 16)
target_include_directories(StartupRetryTests PRIVATE src "${CMAKE_CURRENT_LIST_DIR}/include")
target_compile_definitions(StartupRetryTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(StartupRetryTests PRIVATE /utf-8 /W4 /EHsc /permissive- /Gy /Gw)
target_link_libraries(StartupRetryTests PRIVATE advapi32)
foreach(target RevenantFix RewardInteropTests SuccessorStatusTests ReconnectMaintenanceTests StartupRetryTests)
  if(TARGET ${target})
    target_link_libraries(${target} PRIVATE NrUiMinHook version)
  endif()
endforeach()
add_executable(UiDispatchGuardTests tests/UiDispatchGuardTests.cpp src/ui_dispatch_guard.cpp)
target_include_directories(UiDispatchGuardTests PRIVATE src)
target_compile_definitions(UiDispatchGuardTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX ELDENNR_UI_GUARD_TESTING)
target_compile_options(UiDispatchGuardTests PRIVATE /utf-8 /W4 /EHsc)
target_link_libraries(UiDispatchGuardTests PRIVATE NrUiMinHook)
add_executable(SessionGuardTests tests/SessionGuardTests.cpp src/session_guards.cpp)
target_include_directories(SessionGuardTests PRIVATE src)
target_compile_definitions(SessionGuardTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX ELDENNR_SESSION_GUARD_TESTING)
target_compile_options(SessionGuardTests PRIVATE /utf-8 /W4 /EHsc)
add_test(NAME SessionGuards COMMAND SessionGuardTests)
add_test(NAME StartupRetryLifecycle COMMAND StartupRetryTests)
add_test(NAME NullUiDispatchGuard COMMAND UiDispatchGuardTests)

add_executable(LanJoinReadinessTests tests/lan_join_readiness_tests.cpp)
add_executable(LanJoinDispatchTests tests/lan_join_dispatch_tests.cpp)
add_executable(LanHallWatchTests tests/lan_hall_watch_tests.cpp)
add_test(NAME LanHallGhostWatch COMMAND LanHallWatchTests)
add_executable(LanGuestHallTests tests/lan_guest_hall_tests.cpp)
add_test(NAME LanGuestHall COMMAND LanGuestHallTests)

foreach(test LanPartyProtocolTests WorldReadinessTests LanJoinReadinessTests LanJoinDispatchTests)
  target_compile_options(${test} PRIVATE /utf-8)
  add_test(NAME ${test} COMMAND ${test})
endforeach()
if(TARGET ReconnectMaintenanceTests)
  add_test(NAME ReconnectMaintenance COMMAND ReconnectMaintenanceTests "${CMAKE_CURRENT_BINARY_DIR}")
endif()
if(TARGET RewardInteropTests)
  add_test(NAME RewardInterop COMMAND RewardInteropTests "$<TARGET_FILE:CoreEffectFixture>")
  add_test(NAME SuccessorStatus COMMAND SuccessorStatusTests)
endif()

# The separate drop repair is historical. Build its fixtures only.
foreach(test DropTransactionTests DropRuntimeTests)
  add_executable(${test} drop-repair/${test}.cpp)
  target_compile_definitions(${test} PRIVATE NOMINMAX)
  target_compile_options(${test} PRIVATE /utf-8 /W4 /WX /EHsc /permissive-)
  add_test(NAME ${test} COMMAND ${test})
endforeach()
