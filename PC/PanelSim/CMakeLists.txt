# Same LVGL build and view as the MCU. Only I/O and the clock come from the PC.
cmake_minimum_required(VERSION 3.22)
project(PanelSim LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(h "${CMAKE_CURRENT_LIST_DIR}/../../01_H743")
set(dep "${h}/ThirdParty")
file(GLOB_RECURSE lv CONFIGURE_DEPENDS "${dep}/lvgl/src/*.c")
add_library(panel_sim SHARED panel_sim.c "${h}/Display/ui.c" "${h}/Display/preview.c"
    "${h}/Display/panel_font.c" "${h}/App/controls.c" ${lv})
target_compile_definitions(panel_sim PRIVATE PANEL_HOST LV_CONF_INCLUDE_SIMPLE)
target_include_directories(panel_sim PRIVATE . "${dep}/lvgl" "${h}/Display"
    "${h}/App" "${h}/Motor" "${h}/Network" "${h}/Protocol")
set_target_properties(panel_sim PROPERTIES PREFIX "")
if(MINGW)
    target_link_options(panel_sim PRIVATE -static-libgcc)
endif()
