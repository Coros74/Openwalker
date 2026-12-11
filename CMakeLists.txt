cmake_minimum_required(VERSION 3.16)
project(PokewalkerX VERSION 0.1.0 LANGUAGES CXX)

option(PWX_BUILD_DESKTOP "Build the SDL2 desktop prototype" ON)
option(PWX_BUILD_TESTS "Build the portable core tests" ON)

add_library(pwx_core
    core/src/framebuffer.cpp
    core/src/walker.cpp
    core/src/walk_state.cpp
    core/src/demo_assets.cpp
)
target_include_directories(pwx_core PUBLIC core/include)
target_compile_features(pwx_core PUBLIC cxx_std_17)
set_target_properties(pwx_core PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(pwx_core PRIVATE /W4)
else()
    target_compile_options(pwx_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(PWX_BUILD_DESKTOP)
    find_package(SDL2 2.0.18 REQUIRED)
    add_executable(PokewalkerX platforms/desktop/main.cpp)
    target_link_libraries(PokewalkerX PRIVATE pwx_core)
    target_compile_definitions(PokewalkerX PRIVATE SDL_MAIN_HANDLED)
    if(TARGET SDL2::SDL2)
        target_link_libraries(PokewalkerX PRIVATE SDL2::SDL2)
    else()
        target_include_directories(PokewalkerX PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(PokewalkerX PRIVATE ${SDL2_LIBRARIES})
    endif()
endif()

if(PWX_BUILD_TESTS)
    enable_testing()
    add_executable(pwx_tests tests/walker_tests.cpp)
    target_link_libraries(pwx_tests PRIVATE pwx_core)
    add_test(NAME pwx_core COMMAND pwx_tests)
    if(PWX_BUILD_DESKTOP)
        add_test(NAME pwx_desktop_smoke COMMAND PokewalkerX --smoke-test)
        set_tests_properties(pwx_desktop_smoke PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
    endif()
endif()
