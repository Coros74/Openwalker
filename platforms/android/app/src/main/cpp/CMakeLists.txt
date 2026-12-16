cmake_minimum_required(VERSION 3.22)
project(OpenWalkerAndroid LANGUAGES CXX)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(PWX_BUILD_DESKTOP OFF CACHE BOOL "" FORCE)
set(PWX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(OW_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../../..")
add_subdirectory("${OW_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/core")
add_library(openwalker SHARED walker_jni.cpp save_preview_jni.cpp save_transaction_jni.cpp
    "${OW_ROOT}/platforms/3ds/native_startup.cpp")
# Cross-compile the shared transport adapter even before its authenticated
# frontend is enabled; no networking is started or permissions requested.
add_dependencies(openwalker pwx_lan_discovery)
target_link_libraries(openwalker PRIVATE pwx_core pwx_local_profile pwx_hgss_content pwx_hgss_preview)
if(PWX_BUILD_SECURE_TRANSPORT)
    target_sources(openwalker PRIVATE wifi_test_jni.cpp wifi_walk_jni.cpp wifi_walk_store.cpp wifi_host_jni.cpp)
    target_compile_definitions(openwalker PRIVATE OW_WIFI_WALK=1)
    target_link_libraries(openwalker PRIVATE pwx_stroll_handoff)
endif()
target_compile_features(openwalker PRIVATE cxx_std_17)
target_compile_options(openwalker PRIVATE -Wall -Wextra -Wpedantic)
# Support Android devices with a 16 KB page size, including newer arm64 phones.
target_link_options(openwalker PRIVATE "-Wl,-z,max-page-size=16384")
