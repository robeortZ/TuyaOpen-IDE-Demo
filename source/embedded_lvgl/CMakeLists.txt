##
# @file CMakeLists.txt
# @brief LVGL photo viewer (standalone variant of demo1).
#/

# APP_PATH
set(APP_PATH ${CMAKE_CURRENT_LIST_DIR})

# APP_NAME
get_filename_component(APP_NAME ${APP_PATH} NAME)

# APP_SRC
aux_source_directory(${APP_PATH}/src APP_SRC)

# APP_INC
set(APP_INC ${APP_PATH}/include)

# APP_OPTIONS
set(APP_OPTIONS "")  # -W

########################################
# Target Configure
########################################
add_library(${EXAMPLE_LIB})
message(STATUS "EXAMPLE_LIB:${APP_PATH}")

target_sources(${EXAMPLE_LIB}
    PRIVATE
        ${APP_SRC}
    )

target_include_directories(${EXAMPLE_LIB}
    PRIVATE
        ${APP_INC}
    )

# Vendored 3rd-party lodepng (PNG decoder): relax the project's -Werror and the
# unused-function warning (encoder helpers are compiled out via NO_COMPILE_*).
set_source_files_properties(
    ${APP_PATH}/src/lodepng.c
    PROPERTIES COMPILE_OPTIONS "-Wno-error;-Wno-unused-function"
    )

target_compile_options(${EXAMPLE_LIB}
    PRIVATE
        ${APP_OPTIONS}
    )

########################################
# Ensure only ONE LittleFS implementation/ABI in the final firmware.
#
# The SDK ships two LittleFS copies: the platform one
# (platform/T5AI/.../components/littlefs) and tal_kv's vendored one
# (src/tal_kv/littlefs). tal_kv also passes a directory-level
# -DLFS_CONFIG=... that changes the LittleFS ABI. If both end up linked,
# bk_lfs_mount() runs against a mismatched ABI and rejects a perfectly valid
# image with "Corrupted dir pair at {0x0, 0x1}".
#
# Mirror your_robot_dog's fix: drop tal_kv's vendored lfs sources, undefine
# LFS_CONFIG for tal_kv, and make it use the platform LittleFS headers.
########################################
if(TARGET tal_kv)
    # 1) Remove tal_kv vendored littlefs sources from this project build.
    get_target_property(_tal_kv_srcs tal_kv SOURCES)
    if(_tal_kv_srcs)
        list(FILTER _tal_kv_srcs EXCLUDE REGEX ".*/src/tal_kv/littlefs/lfs\\.c$")
        list(FILTER _tal_kv_srcs EXCLUDE REGEX ".*/src/tal_kv/littlefs/lfs_util\\.c$")
        set_property(TARGET tal_kv PROPERTY SOURCES "${_tal_kv_srcs}")
    endif()

    # 2) tal_kv sources have built-in guards to avoid including tal_kv's lfs_config.h.
    target_compile_definitions(tal_kv PRIVATE TAL_KV_USE_PLATFORM_LITTLEFS=1)

    # 3) tal_kv's directory-level -DLFS_CONFIG=... would change the LittleFS ABI.
    #    Undefine it so tal_kv uses platform LittleFS defaults.
    target_compile_options(tal_kv PRIVATE "-ULFS_CONFIG")

    # 4) Make tal_kv (and consumers via tal_kv.h) pick platform lfs.h/lfs_util.h first.
    set(_platform_lfs_inc "${CMAKE_SOURCE_DIR}/platform/T5AI/t5_os/ap/components/littlefs")
    target_include_directories(tal_kv BEFORE PUBLIC "${_platform_lfs_inc}")

    # 5) If tal_kv still includes "lfs_config.h", force it to use our no-op shim.
    target_include_directories(tal_kv BEFORE PUBLIC "${APP_PATH}/include")
endif()
