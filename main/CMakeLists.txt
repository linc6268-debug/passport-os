# git 版本：构建期生成头文件（见 gen_git_rev.cmake），避免"重新 configure 才更新"。
set(GIT_REV_HDR ${CMAKE_CURRENT_BINARY_DIR}/git_rev.h)

# 调试构建开关：默认 OFF，正式固件不含串口命令与截帧。
option(PASSPORT_DEBUG_TOOLS "Build with serial debug console (capture + scripted keys)" OFF)
set(DBG_SRCS "")
if(PASSPORT_DEBUG_TOOLS)
    list(APPEND DBG_SRCS "dbg_console.c" "dbg_capture.c")
endif()

idf_component_register(
    SRCS "main.c"
         "app_input.c"
         "app_power.c"
         "app_monitor.c"
         "nav.c"
         "nav_core.c"
         "page_lock.c"
         "page_menu.c"
         "page_diag.c"
         "page_settings.c"
         "page_set_clock.c"
         "page_about.c"
         "ui_kit.c"
         "ui_clock.c"
         "ui_list_math.c"
         "svc_config.c"
         "svc_time.c"
         "svc_power.c"
         "ui_font_cjk_14.c"
         "ui_font_cjk_20.c"
         "ui_font_clock_64.c"
         ${DBG_SRCS}
    INCLUDE_DIRS "."
    REQUIRES bsp esp_hw_support nvs_flash
    PRIV_REQUIRES esp_timer spi_flash esp_app_format
)

# 构建期强制校验字库覆盖：缺字在屏幕上只表现为"空白/方框"，不会报错。
# 让它在编译时失败，比让用户在设备上发现好。
find_program(PASSPORT_PYTHON NAMES python python3)
if(PASSPORT_PYTHON)
    add_custom_target(passport_font_check ALL
        COMMAND ${PASSPORT_PYTHON} ${CMAKE_CURRENT_LIST_DIR}/../tools/check_glyphs.py
        WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/..
        COMMENT "检查中文字库覆盖（缺字则构建失败）"
        VERBATIM)
    add_dependencies(${COMPONENT_LIB} passport_font_check)
endif()

# 只对该组件生效，不污染其它组件。
# 构建前刷新版本头；只有内容变化才重写，配合 OBJECT_DEPENDS 让 page_about 精确重编。
add_custom_target(passport_git_rev
    COMMAND ${CMAKE_COMMAND} -DREPO=${CMAKE_CURRENT_SOURCE_DIR}/..
                              -DOUT=${GIT_REV_HDR}
                              -P ${CMAKE_CURRENT_SOURCE_DIR}/gen_git_rev.cmake
    BYPRODUCTS ${GIT_REV_HDR}
    COMMENT "刷新 git 版本头（仅内容变化时重写）"
    VERBATIM)
add_dependencies(${COMPONENT_LIB} passport_git_rev)
target_include_directories(${COMPONENT_LIB} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
set_source_files_properties(page_about.c PROPERTIES OBJECT_DEPENDS ${GIT_REV_HDR})

if(PASSPORT_DEBUG_TOOLS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PASSPORT_DEBUG_TOOLS=1)
endif()

if(PASSPORT_SLEEP_PROBE)
    target_sources(${COMPONENT_LIB} PRIVATE dbg_sleep.c)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PASSPORT_SLEEP_PROBE=1)
endif()
