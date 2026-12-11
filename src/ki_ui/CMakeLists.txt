##
# @file CMakeLists.txt
# @brief ki-board LVGL UI: splash, home, task, dock, settings, chat, snake,
#        2048, calendar, weather, theme + MCP tools.
##

set(KI_UI_PATH ${CMAKE_CURRENT_LIST_DIR})

file(GLOB_RECURSE KI_UI_SRCS "${KI_UI_PATH}/*.c")

# The board UI uses one font only: the same puhui 18 font as your_chat_bot.
# Drop the legacy ki_font_10/12 sources and compile the shared font directly.
list(FILTER KI_UI_SRCS EXCLUDE REGEX "/fonts/ki_font_.*\\.c$")
list(APPEND KI_UI_SRCS "${KI_UI_PATH}/../display2/ui_wechat/fonts/ui_font_puhui_18_2.c")

target_sources(${EXAMPLE_LIB}
    PRIVATE
        ${KI_UI_SRCS}
)

target_include_directories(${EXAMPLE_LIB}
    PRIVATE
        ${KI_UI_PATH}
)
