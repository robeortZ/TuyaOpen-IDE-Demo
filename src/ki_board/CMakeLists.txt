##
# @file CMakeLists.txt
# @brief ki-board hardware layer: ST7789 display registration, key/EC11 scan,
#        千问办公 task store and the battery gauge.
##

set(KI_BOARD_PATH ${CMAKE_CURRENT_LIST_DIR})

file(GLOB_RECURSE KI_BOARD_SRCS "${KI_BOARD_PATH}/*.c")

target_sources(${EXAMPLE_LIB}
    PRIVATE
        ${KI_BOARD_SRCS}
)

target_include_directories(${EXAMPLE_LIB}
    PRIVATE
        ${KI_BOARD_PATH}
)
