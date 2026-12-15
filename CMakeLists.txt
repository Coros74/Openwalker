cmake_minimum_required(VERSION 3.16)
project(OpenWalker VERSION 0.1.0 LANGUAGES CXX)

option(PWX_BUILD_DESKTOP "Build the SDL2 desktop prototype" ON)
option(PWX_BUILD_TESTS "Build the portable core tests" ON)
option(PWX_WITH_HGSS_DEMO "Include the optional built-in HGSS demo catalog" ON)

# Optional transport adapter; gameplay and save handlers never depend on sockets.
if(PWX_BUILD_DESKTOP OR PWX_BUILD_TESTS OR ANDROID)
    add_library(pwx_lan_discovery transport/src/discovery.cpp transport/src/lan_udp.cpp
        transport/src/endpoint.cpp transport/src/lan_tcp.cpp)
    target_include_directories(pwx_lan_discovery PUBLIC transport/include)
    target_compile_features(pwx_lan_discovery PUBLIC cxx_std_17)
    if(WIN32)
        target_link_libraries(pwx_lan_discovery PUBLIC ws2_32)
    endif()
endif()

add_library(pwx_core
    core/src/framebuffer.cpp
    core/src/ui_theme.cpp
    core/src/sound_theme.cpp
    core/src/walker.cpp
    core/src/walk_state.cpp
    core/src/demo_assets.cpp
    core/src/dowsing.cpp
    core/src/dowsing_view.cpp
    core/src/route.cpp
    core/src/inventory.cpp
    core/src/checkpoint.cpp
    core/src/diary.cpp
    core/src/peer.cpp
    core/src/session.cpp
    core/src/encounter.cpp
    core/src/radar.cpp
    core/src/battle.cpp
    core/src/radar_view.cpp
)
target_include_directories(pwx_core PUBLIC core/include)
target_compile_features(pwx_core PUBLIC cxx_std_17)
set_target_properties(pwx_core PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(pwx_core PRIVATE /W4)
else()
    target_compile_options(pwx_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(PWX_WITH_HGSS_DEMO OR PWX_BUILD_TESTS)
    add_library(pwx_hgss_content content/hgss/src/refreshing_field.cpp content/hgss/src/courses.cpp)
    target_include_directories(pwx_hgss_content PUBLIC content/hgss/include)
    target_link_libraries(pwx_hgss_content PUBLIC pwx_core)
endif()

# Host-side HGSS preview is never linked into the portable walker core.
if(PWX_WITH_HGSS_DEMO OR PWX_BUILD_TESTS)
    add_library(pwx_hgss_preview host/hgss/save_preview.cpp)
    target_include_directories(pwx_hgss_preview PUBLIC host/include)
    target_link_libraries(pwx_hgss_preview PRIVATE pwx_hgss_content)
    target_compile_features(pwx_hgss_preview PUBLIC cxx_std_17)
endif()

add_library(pwx_local_profile platforms/common/local_profile.cpp)
target_include_directories(pwx_local_profile PUBLIC platforms/common)
target_link_libraries(pwx_local_profile PUBLIC pwx_core)

if(PWX_BUILD_DESKTOP)
    find_package(SDL2 2.0.18 REQUIRED)
    add_executable(OpenWalker platforms/desktop/main.cpp)
    target_link_libraries(OpenWalker PRIVATE pwx_core pwx_local_profile)
    if(PWX_WITH_HGSS_DEMO)
        target_link_libraries(OpenWalker PRIVATE pwx_hgss_content)
        target_compile_definitions(OpenWalker PRIVATE PWX_WITH_HGSS_DEMO=1)
    else()
        target_compile_definitions(OpenWalker PRIVATE PWX_WITH_HGSS_DEMO=0)
    endif()
    target_compile_definitions(OpenWalker PRIVATE SDL_MAIN_HANDLED)
    if(TARGET SDL2::SDL2)
        target_link_libraries(OpenWalker PRIVATE SDL2::SDL2)
    else()
        target_include_directories(OpenWalker PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(OpenWalker PRIVATE ${SDL2_LIBRARIES})
    endif()
endif()

if(PWX_BUILD_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)
    add_executable(pwx_discovery_tests tests/discovery_tests.cpp)
    target_link_libraries(pwx_discovery_tests PRIVATE pwx_lan_discovery Threads::Threads)
    add_test(NAME pwx_discovery COMMAND pwx_discovery_tests)
    add_executable(pwx_tcp_tests tests/lan_tcp_tests.cpp)
    target_link_libraries(pwx_tcp_tests PRIVATE pwx_lan_discovery Threads::Threads)
    add_test(NAME pwx_tcp COMMAND pwx_tcp_tests)
    add_executable(pwx_hgss_preview_cli tests/native_save_preview_cli.cpp)
    target_link_libraries(pwx_hgss_preview_cli PRIVATE pwx_hgss_preview)
    add_executable(pwx_hgss_transaction_cli tests/native_save_transaction_cli.cpp)
    target_link_libraries(pwx_hgss_transaction_cli PRIVATE pwx_hgss_preview)
    add_executable(pwx_tests tests/walker_tests.cpp)
    target_link_libraries(pwx_tests PRIVATE pwx_core pwx_hgss_content)
    add_test(NAME pwx_core COMMAND pwx_tests)
    add_executable(pwx_dowsing_tests tests/dowsing_tests.cpp)
    target_link_libraries(pwx_dowsing_tests PRIVATE pwx_core pwx_hgss_content)
    add_test(NAME pwx_dowsing COMMAND pwx_dowsing_tests)
    add_executable(pwx_radar_tests tests/radar_tests.cpp)
    target_link_libraries(pwx_radar_tests PRIVATE pwx_core pwx_hgss_content)
    add_test(NAME pwx_radar COMMAND pwx_radar_tests)
    add_executable(pwx_course_tests tests/course_tests.cpp)
    target_link_libraries(pwx_course_tests PRIVATE pwx_core pwx_hgss_content)
    add_test(NAME pwx_courses COMMAND pwx_course_tests)
    add_executable(pwx_profile_tests tests/profile_tests.cpp)
    target_link_libraries(pwx_profile_tests PRIVATE pwx_local_profile pwx_hgss_content)
    add_test(NAME pwx_profile COMMAND pwx_profile_tests)
    add_executable(pwx_settings_tests tests/settings_tests.cpp)
    target_link_libraries(pwx_settings_tests PRIVATE pwx_core pwx_hgss_content)
    add_test(NAME pwx_settings COMMAND pwx_settings_tests)
    add_executable(pwx_social_tests tests/social_tests.cpp)
    target_link_libraries(pwx_social_tests PRIVATE pwx_local_profile pwx_hgss_content)
    add_test(NAME pwx_social COMMAND pwx_social_tests)
    add_executable(pwx_diary_tests tests/diary_tests.cpp)
    target_link_libraries(pwx_diary_tests PRIVATE pwx_local_profile pwx_hgss_content)
    add_test(NAME pwx_diary COMMAND pwx_diary_tests)
    add_executable(pwx_menu_tests tests/menu_tests.cpp)
    target_link_libraries(pwx_menu_tests PRIVATE pwx_core)
    add_test(NAME pwx_menu COMMAND pwx_menu_tests)
    add_executable(pwx_peer_tests tests/peer_tests.cpp)
    target_link_libraries(pwx_peer_tests PRIVATE pwx_local_profile)
    add_test(NAME pwx_peers COMMAND pwx_peer_tests)
    add_executable(pwx_session_tests tests/session_tests.cpp)
    target_link_libraries(pwx_session_tests PRIVATE pwx_local_profile)
    add_test(NAME pwx_session COMMAND pwx_session_tests ${CMAKE_CURRENT_SOURCE_DIR}/examples/custom-session.json)
    add_executable(pwx_transfer_tests tests/transfer_tests.cpp)
    target_link_libraries(pwx_transfer_tests PRIVATE pwx_local_profile)
    add_test(NAME pwx_transfer COMMAND pwx_transfer_tests ${CMAKE_CURRENT_SOURCE_DIR}/examples/custom-session.json)
    add_executable(pwx_sound_theme_tests tests/sound_theme_tests.cpp)
    target_link_libraries(pwx_sound_theme_tests PRIVATE pwx_core pwx_hgss_content)
    add_test(NAME pwx_sound_theme COMMAND pwx_sound_theme_tests)
    add_executable(pwx_ui_theme_tests tests/ui_theme_tests.cpp)
    target_link_libraries(pwx_ui_theme_tests PRIVATE pwx_core)
    add_test(NAME pwx_ui_theme COMMAND pwx_ui_theme_tests ${CMAKE_CURRENT_SOURCE_DIR}/examples/ui-theme.json ${CMAKE_CURRENT_SOURCE_DIR}/examples/custom-session.json)
    if(MSVC)
        # Regression fixtures keep many complete walkers and checkpoints live
        # at once. Reserve more stack for these test executables only.
        foreach(target pwx_tests pwx_dowsing_tests pwx_radar_tests pwx_course_tests
                pwx_profile_tests pwx_settings_tests pwx_social_tests pwx_diary_tests
                pwx_menu_tests pwx_peer_tests pwx_session_tests pwx_transfer_tests pwx_ui_theme_tests pwx_sound_theme_tests)
            target_link_options(${target} PRIVATE /STACK:4194304)
        endforeach()
    endif()
    if(PWX_BUILD_DESKTOP)
        add_test(NAME pwx_desktop_session_smoke COMMAND OpenWalker --session ${CMAKE_CURRENT_SOURCE_DIR}/examples/custom-session.json --steps 1000 --snapshot custom-session.bmp)
        set_tests_properties(pwx_desktop_session_smoke PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
        if(PWX_WITH_HGSS_DEMO)
            add_test(NAME pwx_desktop_smoke COMMAND OpenWalker --smoke-test)
            add_test(NAME pwx_desktop_course_smoke COMMAND OpenWalker --course 22 --steps 10000 --snapshot-dowsing yellow-forest.bmp)
            add_test(NAME pwx_desktop_course_invalid COMMAND OpenWalker --course 27)
            set_tests_properties(pwx_desktop_course_invalid PROPERTIES WILL_FAIL TRUE)
            set_tests_properties(pwx_desktop_smoke pwx_desktop_course_smoke PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
        endif()
    endif()
endif()
